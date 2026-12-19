#include "todo_rows.h"
#include "desktop/overlay.h"
#include "desktop/todo_composer.h"
#include "desktop/todo_note.h"
#include "i18n/contexts.h"
#include "todo/schedule.h"
#include <QApplication>
#include <QClipboard>
#include <QContextMenuEvent>
#include <QDir>
#include <QDropEvent>
#include <QFileDialog>
#include <QHeaderView>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QMenu>
#include <QMimeData>
#include <QPainter>
#include <QPushButton>
#include <QSaveFile>
#include <QScreen>
#include <QScrollBar>
#include <QShortcut>
#include <QSignalBlocker>
#include <QAction>
#include <QStackedWidget>
#include <QStringDecoder>
#include <QStyledItemDelegate>
#include <QTextBlock>
#include <QTextDocument>
#include <QToolTip>
#include <QTreeWidgetItemIterator>
#include <QToolButton>
#include <QVBoxLayout>

namespace pet {
namespace {
constexpr int box = 15, boxLeft = 4, textLeft = 26, rowPadding = 5, previewGap = 2, maxUndos = 20;
// A subtask's row starts one level in; its box sits under its task's words.
constexpr int subBox = 13, subBoxLeft = 16, subTextLeft = 36, subPadding = 3;
const QColor ink("#453324"), muted("#7a6450"), accent("#8a4b12"), soft("#f3e3c3"), paper("#fff7e3");
// The important mark is orange, not red: red is the session badge.
const QColor important("#e8741a"), todayInk("#9a4a00"), todayFill("#ffe0bd"), lateInk("#b3261e"), lateFill("#ffdcd6"), laterFill("#ece6da");
constexpr int chipGap = 6, markSize = 16;
constexpr QSize usualSize(380, 520), pictureSize(520, 640);
constexpr int screenMargin = 24, projectRow = 40, buttonSide = 28;

// What a row says about a task's note: how many pictures it has, and its first line of words without the Markdown.
std::pair<int, QString> preview(const QString &note) {
    static const QRegularExpression picture("!\\[[^\\]]*\\]\\([^)\\n]*\\)");
    const int count = note.count(picture);
    auto words = note;
    QTextDocument document;
    document.setMarkdown(words.remove(picture).left(500), QTextDocument::MarkdownFeatures(QTextDocument::MarkdownDialectGitHub) | QTextDocument::MarkdownNoHTML);
    for (const auto &line : document.toPlainText().split('\n'))
        if (!line.trimmed().isEmpty()) return {count, line.simplified()};
    return {count, {}};
}

class Delegate : public QStyledItemDelegate {
public:
    explicit Delegate(TodoTree *tree) : QStyledItemDelegate(tree), tree_(tree) {}
    static bool header(const QModelIndex &index) { return index.data(TodoTree::HeaderRole).toBool(); }
    static int kind(const QModelIndex &index) { return index.data(TodoTree::KindRole).toInt(); }
    // The › of a project or an empty list, and a project's + left of it.
    static QRect openButton(const QRect &row) { return {row.right() - buttonSide - 3, row.center().y() - buttonSide / 2 + 1, buttonSide, buttonSide}; }
    static QRect addButton(const QRect &row) { return openButton(row).translated(-buttonSide - 4, 0); }
    static QFont chipFont(const QFont &base) {
        auto font = base;
        if (font.pointSizeF() > 0) font.setPointSizeF(font.pointSizeF() * 0.88);
        font.setBold(true);
        return font;
    }
    static bool noted(const QModelIndex &index) { return !index.data(TodoTree::NoteRole).toString().isEmpty(); }
    static QFont previewFont(const QFont &base) {
        auto font = chipFont(base);
        font.setBold(false);
        return font;
    }
    // The height of the box and the title: the preview of a note starts below it.
    int titleHeight(const QFont &font, const QModelIndex &index) const {
        const auto text = QFontMetrics(font).boundingRect(QRect(0, 0, textWidth(font, index), 10000), Qt::TextWordWrap,
                                                          index.data(Qt::DisplayRole).toString());
        return qMax(box, text.height());
    }
    // The ⋯ at the end of a task's row.
    static QRect menuButton(const QRect &row) { return {row.right() - 4 - markSize, row.top() + rowPadding, markSize, markSize}; }
    // The room the ⋯, the note mark, the "!" and the due label take at the end of a row.
    static int chipsWidth(const QFont &base, const QModelIndex &index) {
        int width = 2 * (markSize + chipGap);
        if (index.data(TodoTree::ImportantRole).toBool()) width += markSize + chipGap;
        if (const auto progress = index.data(TodoTree::ProgressRole).toString(); !progress.isEmpty())
            width += QFontMetrics(chipFont(base)).horizontalAdvance(progress) + 14 + chipGap;
        const auto due = index.data(TodoTree::DueRole).toString();
        if (!due.isEmpty()) width += QFontMetrics(chipFont(base)).horizontalAdvance(due) + 14 + chipGap;
        return width;
    }
    static int depthOf(QModelIndex index) {
        int depth = 0;
        for (index = index.parent(); index.isValid(); index = index.parent()) ++depth;
        return depth;
    }
    int textWidth(const QFont &font, const QModelIndex &index) const {
        const int depth = depthOf(index) * tree_->indentation();
        if (kind(index) == TodoTree::Subtask) return qMax(60, tree_->viewport()->width() - depth - subTextLeft - 6);
        return qMax(60, tree_->viewport()->width() - depth - textLeft - 4 - chipsWidth(font, index));
    }
    int subHeight(const QFont &font, const QModelIndex &index) const {
        const auto text = QFontMetrics(font).boundingRect(QRect(0, 0, textWidth(font, index), 10000), Qt::TextWordWrap,
                                                          index.data(Qt::DisplayRole).toString());
        return qMax(subBox, text.height()) + 2 * subPadding;
    }
    QSize sizeHint(const QStyleOptionViewItem &option, const QModelIndex &index) const override {
        switch (kind(index)) {
        case TodoTree::Project: return {100, projectRow};
        case TodoTree::EmptyList: return {100, projectRow - 2};
        case TodoTree::Label: return {100, QFontMetrics(chipFont(option.font)).height() + 4};
        case TodoTree::Heading: case TodoTree::Fold: case TodoTree::Hint: return {100, option.fontMetrics.height() + 2 * rowPadding};
        case TodoTree::Subtask: return {100, subHeight(option.font, index)};
        default: break;
        }
        const int second = noted(index) ? QFontMetrics(previewFont(option.font)).height() + previewGap : 0;
        return {100, titleHeight(option.font, index) + second + 2 * rowPadding};
    }
    void paint(QPainter *painter, const QStyleOptionViewItem &option, const QModelIndex &index) const override {
        painter->save();
        painter->setRenderHint(QPainter::Antialiasing);
        const QRect row = option.rect;
        const bool selected = option.state & QStyle::State_Selected;
        if (const int how = kind(index); how == TodoTree::Project || how == TodoTree::EmptyList) {
            painter->setPen(QPen(QColor(selected ? "#8a4b12" : "#d8c4a0"), 1)); painter->setBrush(QColor("#f6dfb6"));
            painter->drawRoundedRect(QRectF(row).adjusted(0.5, 2.5, -0.5, -1.5), 8, 8);
        } else if (selected) {
            painter->setPen(Qt::NoPen); painter->setBrush(soft);
            painter->drawRoundedRect(row.adjusted(0, 1, 0, -1), 8, 8);
        }
        auto font = option.font;
        const auto text = index.data(Qt::DisplayRole).toString();
        const auto arrowAt = [&](const QColor &colour) {
            const bool open = tree_->isExpanded(index);
            const qreal x = row.left() + 9, y = row.center().y() + 1;
            painter->setPen(Qt::NoPen); painter->setBrush(colour);
            painter->drawPolygon(open ? QPolygonF{{x - 4, y - 2}, {x + 4, y - 2}, {x, y + 3}}
                                      : QPolygonF{{x - 2, y - 4}, {x + 3, y}, {x - 2, y + 4}});
        };
        const auto button = [&](const QRect &area, const QString &mark) {
            painter->setPen(QPen(QColor("#d8c4a0"), 1)); painter->setBrush(QColor("#fffdf6"));
            painter->drawRoundedRect(QRectF(area).adjusted(0.5, 0.5, -0.5, -0.5), 7, 7);
            auto big = option.font; big.setBold(true);
            painter->setFont(big); painter->setPen(ink);
            painter->drawText(area, Qt::AlignCenter, mark);
        };
        if (const int how = kind(index); how == TodoTree::Project || how == TodoTree::EmptyList) {
            const bool project = how == TodoTree::Project;
            if (project) arrowAt(ink);
            button(openButton(row), QStringLiteral("›"));
            if (project) button(addButton(row), QStringLiteral("+"));
            const int right = (project ? addButton(row) : openButton(row)).left() - 8;
            font.setBold(true); painter->setFont(font);
            const bool late = index.data(TodoTree::UrgencyRole).toInt() == TodoTree::Overdue;
            painter->setPen(late ? todayInk : ink);
            const auto count = QString::number(index.data(TodoTree::CountRole).toInt());
            const int width = painter->fontMetrics().horizontalAdvance(count);
            painter->drawText(QRect(right - width, row.top(), width, row.height()), Qt::AlignVCenter | Qt::AlignRight, count);
            painter->setPen(ink);
            const int left = row.left() + (project ? 20 : 12);
            const QRect name(left, row.top(), right - width - 8 - left, row.height());
            painter->drawText(name, Qt::AlignVCenter | Qt::AlignLeft, painter->fontMetrics().elidedText(text, Qt::ElideRight, name.width()));
        } else if (how == TodoTree::Label) {
            painter->setFont(chipFont(option.font)); painter->setPen(muted);
            painter->drawText(row.adjusted(boxLeft, 0, 0, -1), Qt::AlignBottom | Qt::AlignLeft, text);
        } else if (how == TodoTree::Hint) {
            font.setItalic(true); painter->setFont(font); painter->setPen(muted);
            painter->drawText(row.adjusted(textLeft, 0, 0, 0), Qt::AlignVCenter | Qt::AlignLeft, text);
        } else if (how == TodoTree::Fold) {
            arrowAt(muted);
            font.setBold(true); painter->setFont(font); painter->setPen(muted);
            painter->drawText(row.adjusted(20, 0, 0, 0), Qt::AlignVCenter | Qt::AlignLeft, text);
        } else if (how == TodoTree::Subtask) {
            const bool done = index.data(TodoTree::SubDoneRole).toBool();
            const QRectF check(row.left() + subBoxLeft, row.top() + subPadding + 1, subBox, subBox);
            painter->setPen(QPen(done ? muted : accent, 1.4)); painter->setBrush(QColor("#fffdf6"));
            painter->drawRoundedRect(check, 3, 3);
            if (done) {
                painter->setPen(QPen(muted, 1.8, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
                painter->drawPolyline(QPolygonF{{check.left() + 2.5, check.center().y()},
                                                {check.center().x() - 1, check.bottom() - 3.5},
                                                {check.right() - 2.5, check.top() + 3.5}});
            }
            font.setStrikeOut(done);
            painter->setFont(font); painter->setPen(done ? muted : ink);
            painter->drawText(row.adjusted(subTextLeft, subPadding, -6, 0), Qt::TextWordWrap | Qt::AlignLeft | Qt::AlignTop, text);
        } else if (header(index)) {
            font.setBold(true); painter->setFont(font); painter->setPen(ink);
            const bool open = tree_->isExpanded(index);
            const qreal x = row.left() + 9, y = row.center().y() + 1;
            const QPolygonF arrow = open ? QPolygonF{{x - 4, y - 2}, {x + 4, y - 2}, {x, y + 3}}
                                         : QPolygonF{{x - 2, y - 4}, {x + 3, y}, {x - 2, y + 4}};
            painter->setBrush(ink); painter->drawPolygon(arrow);
            const int count = index.data(TodoTree::CountRole).toInt();
            painter->drawText(row.adjusted(18, 0, 0, 0), Qt::AlignVCenter | Qt::AlignLeft,
                              open || !count ? text : QString("%1 (%2)").arg(text).arg(count));
        } else {
            const bool done = index.data(TodoTree::DoneRole).toBool();
            const QRectF check(row.left() + boxLeft, row.top() + rowPadding + 1, box, box);
            painter->setPen(QPen(done ? muted : accent, 1.6)); painter->setBrush(QColor("#fffdf6"));
            painter->drawRoundedRect(check, 3.5, 3.5);
            if (done) {
                painter->setPen(QPen(muted, 2, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
                painter->drawPolyline(QPolygonF{{check.left() + 3, check.center().y()},
                                                {check.center().x() - 1, check.bottom() - 4},
                                                {check.right() - 3, check.top() + 4}});
            }
            painter->setFont(font); painter->setPen(done ? muted : ink);
            painter->drawText(row.adjusted(textLeft, rowPadding, -4 - chipsWidth(option.font, index), 0),
                              Qt::TextWordWrap | Qt::AlignLeft | Qt::AlignTop, text);
            int right = row.right() - 4;
            const int top = row.top() + rowPadding;
            if (option.state & (QStyle::State_MouseOver | QStyle::State_Selected)) {
                painter->setPen(Qt::NoPen); painter->setBrush(muted);
                const QPointF centre = QRectF(menuButton(row)).center();
                for (int i = -1; i <= 1; ++i) painter->drawEllipse(centre + QPointF(i * 5.0, 0), 1.6, 1.6);
            }
            // A note shows below the title: a picture mark when it has any, then its first words.
            if (noted(index)) {
                const auto small = previewFont(option.font);
                const QFontMetrics metrics(small);
                qreal left = row.left() + textLeft;
                const qreal second = row.top() + rowPadding + titleHeight(option.font, index) + previewGap;
                if (index.data(TodoTree::PicturesRole).toInt() > 0) {
                    const QRectF frame(left + 0.5, second + (metrics.height() - 11) / 2.0, 14, 11);
                    painter->setPen(QPen(accent, 1.3, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin)); painter->setBrush(Qt::NoBrush);
                    painter->drawRoundedRect(frame, 2, 2);
                    painter->drawPolyline(QPolygonF{{frame.left() + 2, frame.bottom() - 2}, {frame.left() + 6, frame.top() + 5},
                                                    {frame.left() + 9, frame.bottom() - 3}, {frame.left() + 11, frame.top() + 6},
                                                    {frame.right() - 1.5, frame.bottom() - 2}});
                    painter->setPen(Qt::NoPen); painter->setBrush(accent);
                    painter->drawEllipse(QPointF(frame.right() - 4, frame.top() + 3.2), 1.3, 1.3);
                    left = frame.right() + 5;
                }
                const QRectF line(left, second, row.right() - 4 - left, metrics.height());
                painter->setFont(small); painter->setPen(muted);
                painter->drawText(line, Qt::AlignLeft | Qt::AlignVCenter | Qt::TextSingleLine,
                                  metrics.elidedText(index.data(TodoTree::PreviewRole).toString(), Qt::ElideRight, int(line.width())));
            } else if (option.state & (QStyle::State_MouseOver | QStyle::State_Selected)) {
                // Where a note would be written.
                auto ink2 = muted;
                ink2.setAlpha(80);
                painter->setPen(QPen(ink2, 1.6, Qt::SolidLine, Qt::RoundCap));
                const qreal left = right - 2 * markSize - chipGap + 2;
                for (int i = 0; i < 3; ++i)
                    painter->drawLine(QPointF(left, top + 4 + i * 4.5), QPointF(left + (i == 2 ? 7 : 12), top + 4 + i * 4.5));
            }
            right -= 2 * (markSize + chipGap);
            if (const auto due = index.data(TodoTree::DueRole).toString(); !due.isEmpty()) {
                const auto urgency = index.data(TodoTree::UrgencyRole).toInt();
                painter->setFont(chipFont(option.font));
                const int width = painter->fontMetrics().horizontalAdvance(due) + 14;
                const QRectF chip(right - width, top - 1, width, markSize + 3);
                painter->setPen(Qt::NoPen);
                painter->setBrush(urgency == TodoTree::Overdue ? lateFill : urgency == TodoTree::Today ? todayFill : laterFill);
                painter->drawRoundedRect(chip, 6, 6);
                painter->setPen(urgency == TodoTree::Overdue ? lateInk : urgency == TodoTree::Today ? todayInk : muted);
                painter->drawText(chip, Qt::AlignCenter, due);
                right -= width + chipGap;
            }
            if (const auto progress = index.data(TodoTree::ProgressRole).toString(); !progress.isEmpty()) {
                painter->setFont(chipFont(option.font));
                const int width = painter->fontMetrics().horizontalAdvance(progress) + 14;
                const QRectF chip(right - width, top - 1, width, markSize + 3);
                const bool all = index.data(TodoTree::SubDoneRole).toBool(); // For a task: every subtask is ticked.
                painter->setPen(Qt::NoPen); painter->setBrush(all ? QColor("#dcefdc") : laterFill);
                painter->drawRoundedRect(chip, 6, 6);
                painter->setPen(all ? QColor("#2b6a3b") : muted);
                painter->drawText(chip, Qt::AlignCenter, progress);
                right -= width + chipGap;
            }
            if (index.data(TodoTree::ImportantRole).toBool()) {
                const QRectF mark(right - markSize, top, markSize, markSize);
                painter->setPen(Qt::NoPen); painter->setBrush(important);
                painter->drawEllipse(mark);
                painter->setFont(chipFont(option.font)); painter->setPen(Qt::white);
                painter->drawText(mark, Qt::AlignCenter, QStringLiteral("!"));
            }
        }
        painter->restore();
    }
    // A click on the box ticks, one on the words edits, one on a heading folds it.
    bool editorEvent(QEvent *event, QAbstractItemModel *, const QStyleOptionViewItem &option, const QModelIndex &index) override {
        if (event->type() != QEvent::MouseButtonRelease) return false;
        const auto *mouse = static_cast<QMouseEvent *>(event);
        if (mouse->button() != Qt::LeftButton) return false;
        auto *item = tree_->itemFromIndex(index);
        const auto slug = index.data(TodoTree::SlugRole).toString();
        switch (kind(index)) {
        case TodoTree::Project:
            if (openButton(option.rect).contains(mouse->position().toPoint())) emit tree_->openRequested(slug);
            else if (addButton(option.rect).contains(mouse->position().toPoint())) emit tree_->addRequested(slug);
            else item->setExpanded(!item->isExpanded());
            return true;
        case TodoTree::EmptyList: emit tree_->openRequested(slug); return true;
        case TodoTree::Label: case TodoTree::Hint: return true;
        case TodoTree::Subtask:
            if (mouse->position().toPoint().x() - option.rect.left() < subTextLeft - 3) emit tree_->toggled(item);
            else tree_->edit(item);
            return true;
        default: break;
        }
        if (header(index)) { item->setExpanded(!item->isExpanded()); return true; }
        const int x = mouse->position().toPoint().x() - option.rect.left();
        if (x < textLeft) { emit tree_->toggled(item); return true; }
        if (const auto button = menuButton(option.rect);
            mouse->position().x() >= button.left() - 2 && mouse->position().y() <= button.bottom() + 4) {
            emit tree_->menuRequested(item, mouse->globalPosition().toPoint());
            return true;
        }
        if (noted(index) && mouse->position().y() - option.rect.top() > rowPadding + titleHeight(option.font, index)) {
            emit tree_->noteRequested(item);
            return true;
        }
        const auto words = option.fontMetrics.boundingRect(QRect(0, 0, textWidth(option.font, index), 10000), Qt::TextWordWrap,
                                                           index.data(Qt::DisplayRole).toString());
        if (x <= textLeft + words.width() + 4) { tree_->edit(item); return true; }
        emit tree_->noteRequested(item);
        return true;
    }
    // What the drawn buttons do, and names cut short.
    bool helpEvent(QHelpEvent *event, QAbstractItemView *view, const QStyleOptionViewItem &option, const QModelIndex &index) override {
        const int how = kind(index);
        if (event->type() == QEvent::ToolTip && (how == TodoTree::Project || how == TodoTree::EmptyList)) {
            const auto name = index.data(Qt::DisplayRole).toString();
            QString words = name;
            if (openButton(option.rect).contains(event->pos())) words = TodoPanel::tr("Open %1").arg(name);
            else if (how == TodoTree::Project && addButton(option.rect).contains(event->pos())) words = TodoPanel::tr("Add a task to %1").arg(name);
            QToolTip::showText(event->globalPos(), words, view);
            return true;
        }
        if (event->type() == QEvent::ToolTip && how == TodoTree::Task && menuButton(option.rect).contains(event->pos())) {
            QToolTip::showText(event->globalPos(), TodoPanel::tr("Task actions"), view);
            return true;
        }
        return QStyledItemDelegate::helpEvent(event, view, option, index);
    }
    QWidget *createEditor(QWidget *parent, const QStyleOptionViewItem &, const QModelIndex &index) const override {
        auto *editor = new QLineEdit(parent);
        // A subtask's row is too short for the padding the panel gives its text fields.
        editor->setStyleSheet(QString("QLineEdit{color:#453324; background:#fffdf6; border:1px solid #d8c4a0; border-radius:6px;%1}")
                                  .arg(kind(index) == TodoTree::Subtask ? " padding:0 3px;" : ""));
        return editor;
    }
    void updateEditorGeometry(QWidget *editor, const QStyleOptionViewItem &option, const QModelIndex &index) const override {
        if (kind(index) == TodoTree::Subtask) {
            editor->setGeometry(option.rect.adjusted(subTextLeft - 4, 1, -4, -1));
            return;
        }
        auto area = option.rect.adjusted(textLeft - 4, 1, 0, -1);
        area.setHeight(titleHeight(option.font, index) + 2 * rowPadding - 2); // The title, not the preview under it.
        editor->setGeometry(area);
    }
    void setEditorData(QWidget *editor, const QModelIndex &index) const override {
        static_cast<QLineEdit *>(editor)->setText(index.data(TodoTree::TextRole).toString());
    }
    void setModelData(QWidget *editor, QAbstractItemModel *, const QModelIndex &index) const override {
        emit tree_->renamed(tree_->itemFromIndex(index), static_cast<QLineEdit *>(editor)->text());
    }
private:
    TodoTree *tree_;
};

QIcon pinIcon(bool pinned) {
    QPixmap pixmap(32, 32); pixmap.fill(Qt::transparent);
    QPainter painter(&pixmap);
    painter.setRenderHint(QPainter::Antialiasing);
    painter.translate(16, 16); painter.rotate(pinned ? 0 : 40);
    painter.setPen(QPen(ink, 2.4, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
    painter.setBrush(pinned ? QBrush(ink) : Qt::NoBrush);
    painter.drawPolygon(QPolygonF{{-6, -12}, {6, -12}, {4, -3}, {9, 3}, {-9, 3}, {-4, -3}});
    painter.drawLine(QPointF(0, 3), QPointF(0, 13));
    return QIcon(pixmap);
}
}

TodoTree::TodoTree(QWidget *parent) : QTreeWidget(parent) {
    setHeaderHidden(true); setColumnCount(1); setRootIsDecorated(false); setIndentation(10);
    setItemDelegate(new Delegate(this));
    setUniformRowHeights(false); setExpandsOnDoubleClick(false);
    setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
    setEditTriggers(QAbstractItemView::NoEditTriggers);
    setDragDropMode(QAbstractItemView::InternalMove);
    setFrameShape(QFrame::NoFrame);
    viewport()->setAutoFillBackground(false);
    setStyleSheet("QTreeWidget{background:transparent; outline:0; selection-background-color:transparent;} QTreeView::item:selected{background:transparent;}"
                  "QTreeView::branch{background:transparent; image:none;}");
}
void TodoTree::edit(QTreeWidgetItem *item) {
    if (editing()) return;
    item->setFlags(item->flags() | Qt::ItemIsEditable);
    setCurrentItem(item);
    editItem(item, 0);
}
void TodoTree::cancelEdit() {
    if (auto *editor = viewport()->findChild<QLineEdit *>()) closeEditor(editor, QAbstractItemDelegate::RevertModelCache);
}
void TodoTree::keyPressEvent(QKeyEvent *event) {
    // The editor passes its Return on; touching the row then would put the old title back before it is committed.
    if (editing()) return;
    auto *item = currentItem();
    const bool task = item && !item->data(0, HeaderRole).toBool();
    const bool whole = task && item->data(0, KindRole).toInt() == Task; // Not one of its subtasks.
    if (whole && event->matches(QKeySequence::Paste)) {
        const auto images = pictures(QGuiApplication::clipboard()->mimeData());
        if (!images.isEmpty()) { emit pictured(item, images); return; }
    }
    if (whole && event->key() == Qt::Key_Right) { emit noteRequested(item); return; }
    if (task && (event->key() == Qt::Key_Menu || (event->key() == Qt::Key_F10 && event->modifiers() == Qt::ShiftModifier))) {
        emit menuRequested(item, viewport()->mapToGlobal(visualItemRect(item).center()));
        return;
    }
    switch (event->key()) {
    case Qt::Key_Space:
    case Qt::Key_Return:
    case Qt::Key_Enter:
        if (const int how = item ? item->data(0, KindRole).toInt() : -1;
            how == EmptyList || (how == Project && (event->modifiers() & Qt::ControlModifier)))
            emit openRequested(item->data(0, SlugRole).toString());
        else if (task && event->key() == Qt::Key_Space) emit toggled(item);
        else if (item && !task) item->setExpanded(!item->isExpanded());
        else if (task) edit(item);
        return;
    case Qt::Key_Delete: if (task) emit removeRequested(item); return;
    case Qt::Key_F2: if (task) edit(item); return;
    case Qt::Key_Up: case Qt::Key_Down: case Qt::Key_Left: case Qt::Key_Right:
    case Qt::Key_Home: case Qt::Key_End: case Qt::Key_PageUp: case Qt::Key_PageDown:
        QTreeWidget::keyPressEvent(event);
        return;
    default: break;
    }
    const auto text = event->text();
    if (!text.isEmpty() && text.at(0).isPrint() && !(event->modifiers() & (Qt::ControlModifier | Qt::AltModifier))) {
        emit typed(text);
        return;
    }
    event->ignore(); // Esc and the panel's shortcuts.
}
void TodoTree::mouseReleaseEvent(QMouseEvent *event) {
    QTreeWidget::mouseReleaseEvent(event);
    // A click on the words opens the editor from the delegate, inside this very event, and the view then clears its
    // state. Left so, Return would reach keyPressEvent as if nothing were edited and open the editor again, with the old title.
    if (const auto *editor = viewport()->findChild<QLineEdit *>(); editor && editor->isVisible() && state() != EditingState)
        setState(EditingState);
}
void TodoTree::contextMenuEvent(QContextMenuEvent *event) {
    event->accept();
    if (event->reason() != QContextMenuEvent::Mouse || editing()) return; // The keys are handled as keys.
    auto *item = itemAt(viewport()->mapFrom(this, event->pos()));
    if (item && !item->data(0, HeaderRole).toBool()) emit menuRequested(item, event->globalPos());
}
void TodoTree::dragEnterEvent(QDragEnterEvent *event) {
    if (event->source() != this && hasPictures(event->mimeData())) { event->acceptProposedAction(); return; }
    QTreeWidget::dragEnterEvent(event);
}
void TodoTree::dragMoveEvent(QDragMoveEvent *event) {
    if (event->source() != this && hasPictures(event->mimeData())) {
        const auto *over = itemAt(event->position().toPoint());
        if (over && !over->data(0, HeaderRole).toBool()) event->acceptProposedAction();
        else event->ignore();
        return;
    }
    QTreeWidget::dragMoveEvent(event);
}
void TodoTree::dropEvent(QDropEvent *event) {
    if (event->source() != this) {
        auto *over = itemAt(event->position().toPoint());
        if (over && over->data(0, KindRole).toInt() == Subtask) over = over->parent(); // Pictures go with the task.
        const auto images = pictures(event->mimeData());
        if (!over || over->data(0, HeaderRole).toBool() || images.isEmpty()) return;
        event->setDropAction(Qt::CopyAction);
        event->accept();
        emit pictured(over, images);
        return;
    }
    auto *item = currentItem();
    auto *target = itemAt(event->position().toPoint());
    // Dropped on a subtask: next to its task.
    if (target && target->data(0, KindRole).toInt() == Subtask) target = target->parent();
    const bool below = dropIndicatorPosition() == QAbstractItemView::BelowItem;
    // The tree never moves rows itself: the file changes, and the rows are built from it again.
    event->setDropAction(Qt::IgnoreAction);
    event->accept();
    if (item && target && item != target && item->data(0, KindRole).toInt() == Task) emit moved(item, target, below);
}
void TodoTree::resizeEvent(QResizeEvent *event) {
    QTreeWidget::resizeEvent(event);
    scheduleDelayedItemsLayout(); // Row heights follow the width the titles wrap to.
}
void TodoTree::closeEditor(QWidget *editor, QAbstractItemDelegate::EndEditHint hint) {
    QTreeWidget::closeEditor(editor, hint);
    emit editingDone();
}

TodoPanel::TodoPanel(todo::Store &store, QWidget *parent) : QWidget(parent), store_(store) {
    now = [] { return QDateTime::currentDateTime(); };
    openFile = openOutside;
    setWindowFlags(Qt::Tool | Qt::FramelessWindowHint | Qt::WindowStaysOnTopHint);
    setAttribute(Qt::WA_TranslucentBackground);
    setAttribute(Qt::WA_MacAlwaysShowToolWindow);
    overlay::prepare(this, true, true);
    setObjectName("todoPanel");
    setFixedSize(usualSize);
    setStyleSheet("#todoPanel{background:transparent;} QLabel{color:#453324;}"
                  "QPushButton{color:#8a4b12; background:#f3e3c3; border:0; border-radius:8px; padding:4px 10px; font-weight:600; min-height:24px;}"
                  "QPushButton:hover, QPushButton:focus{background:#ecd3a5;}"
                  "QPushButton#tab{color:#453324; background:#fffdf6; border:1px solid #d8c4a0;}"
                  "QPushButton#tab:checked{background:#fbe0bd; border-color:#8a4b12;}"
                  "QToolButton{color:#453324; background:transparent; border:0; border-radius:8px; padding:3px 6px; font-weight:700;}"
                  "QToolButton:hover, QToolButton:focus{background:#f3e3c3;} QToolButton::menu-indicator{image:none;}"
                  "QLineEdit, QPlainTextEdit{color:#453324; background:#fffdf6; border:1px solid #d8c4a0; border-radius:8px; padding:4px;}"
                  "QScrollBar:vertical{background:transparent; width:6px; margin:0;}"
                  "QScrollBar::handle:vertical{background:#d8c4a0; border-radius:3px; min-height:24px;}"
                  "QScrollBar::add-line, QScrollBar::sub-line, QScrollBar::add-page, QScrollBar::sub-page{background:none; height:0;}");
    auto *root = new QVBoxLayout(this);
    root->setContentsMargins(12, 10, 12, 10); root->setSpacing(6);

    auto *top = new QHBoxLayout;
    back_ = new QToolButton(this); back_->setObjectName("todoBack");
    picker_ = new QToolButton(this); picker_->setObjectName("todoLists");
    pin_ = new QToolButton(this); pin_->setObjectName("todoPin"); pin_->setCheckable(true); pin_->setIcon(pinIcon(false));
    menu_ = new QToolButton(this); menu_->setObjectName("todoMenu"); menu_->setText(QStringLiteral("⋯"));
    top->addWidget(back_); top->addWidget(picker_); top->addStretch(1); top->addWidget(menu_); top->addWidget(pin_);
    root->addLayout(top);

    pages_ = new QStackedWidget(this);
    root->addWidget(pages_, 1);

    auto *lists = new QWidget;
    auto *listsLayout = new QVBoxLayout(lists); listsLayout->setContentsMargins(0, 0, 0, 0); listsLayout->setSpacing(6);
    auto *tabs = new QHBoxLayout; tabs->setSpacing(0);
    checklistTab_ = new QPushButton(lists); markdownTab_ = new QPushButton(lists);
    for (auto *tab : {checklistTab_, markdownTab_}) { tab->setObjectName("tab"); tab->setCheckable(true); tabs->addWidget(tab, 1); }
    checklistTab_->setChecked(true);
    listsLayout->addLayout(tabs);
    makeOverviewParts(listsLayout);
    views_ = new QStackedWidget(lists);
    auto *checklist = new QWidget;
    auto *checklistLayout = new QVBoxLayout(checklist); checklistLayout->setContentsMargins(0, 0, 0, 0);
    tree_ = new TodoTree(checklist);
    composer_ = new TodoComposer(checklist);
    composer_->now = [this] { return now(); };
    checklistLayout->addWidget(tree_, 1); checklistLayout->addWidget(composer_);
    editor_ = new NoteEdit; editor_->setObjectName("todoMarkdown");
    views_->addWidget(checklist); views_->addWidget(editor_);
    listsLayout->addWidget(views_, 1);
    pages_->addWidget(lists);

    const auto page = [this] {
        auto *widget = new QWidget;
        auto *layout = new QVBoxLayout(widget); layout->setContentsMargins(4, 4, 4, 4); layout->setSpacing(10);
        pages_->addWidget(widget);
        return layout;
    };
    auto *folders = page();
    foldersTitle_ = new QLabel; foldersTitle_->setWordWrap(true); foldersTitle_->setTextFormat(Qt::PlainText);
    folderRows_ = new QVBoxLayout;
    linkFolder_ = new QPushButton; foldersBack_ = new QPushButton;
    folders->addWidget(foldersTitle_); folders->addLayout(folderRows_); folders->addWidget(linkFolder_);
    folders->addStretch(1); folders->addWidget(foldersBack_);
    auto *naming = page();
    nameLabel_ = new QLabel; name_ = new QLineEdit; name_->setObjectName("todoName"); name_->setMaxLength(60);
    nameOk_ = new QPushButton; nameCancel_ = new QPushButton;
    auto *nameButtons = new QHBoxLayout; nameButtons->addStretch(1); nameButtons->addWidget(nameCancel_); nameButtons->addWidget(nameOk_);
    naming->addStretch(1); naming->addWidget(nameLabel_); naming->addWidget(name_); naming->addLayout(nameButtons); naming->addStretch(1);
    note_ = new NotePage;
    pages_->addWidget(note_);

    auto *footer = new QHBoxLayout;
    status_ = new QLabel(this); status_->setObjectName("todoStatus"); status_->setTextFormat(Qt::PlainText);
    status_->setStyleSheet("color:#7a6450;"); status_->setWordWrap(true);
    action_ = new QPushButton(this); action_->setObjectName("todoAction");
    otherAction_ = new QPushButton(this); otherAction_->setObjectName("todoOtherAction");
    footer->addWidget(status_, 1); footer->addWidget(action_); footer->addWidget(otherAction_);
    root->addLayout(footer);
    action_->hide(); otherAction_->hide();

    saveTimer_.setSingleShot(true); saveTimer_.setInterval(600);
    connect(&saveTimer_, &QTimer::timeout, this, [this] { if (noteDirty_) saveNote(); else flush(false); });
    statusTimer_.setSingleShot(true); statusTimer_.setInterval(8000);
    connect(&statusTimer_, &QTimer::timeout, this, [this] { setStatus(markdown_ ? tr("%1 · saved").arg(list_ + ".md") : QString()); });
    connect(editor_, &QPlainTextEdit::textChanged, this, [this] {
        if (loading_) return;
        dirty_ = true;
        if (!conflicted_) { setStatus(QString()); saveTimer_.start(); }
    });
    // A shorthand left on the line being typed is converted once the cursor leaves it.
    connect(editor_, &QPlainTextEdit::cursorPositionChanged, this, [this] {
        if (loading_ || !unexpanded_ || conflicted_) return;
        const auto line = editor_->textCursor().block().text();
        if (todo::expandShorthands(line, now()) == line) { dirty_ = true; saveTimer_.start(); }
    });
    connect(tree_, &TodoTree::noteRequested, this, &TodoPanel::openNote, Qt::QueuedConnection);
    // While the drop is handled its item stays; the rows are rebuilt afterwards.
    connect(tree_, &TodoTree::pictured, this, &TodoPanel::attach, Qt::QueuedConnection);
    connect(note_, &NotePage::back, this, &TodoPanel::leaveNote);
    connect(note_, &NotePage::openRequested, this, [this](const QString &path) { openFile(path); });
    connect(note_, &NotePage::picturesChanged, this, &TodoPanel::fit);
    connect(note_, &NotePage::edited, this, [this] {
        noteDirty_ = true;
        if (!noteConflicted_) { setStatus(QString()); saveTimer_.start(); }
    });
    const auto intoNote = [this](const QVector<QImage> &images) {
        for (const auto &link : file(noteSlug_, noteTitle_, images)) note_->insertLink(link);
    };
    note_->editor()->picture = intoNote;
    connect(note_, &NotePage::dropped, this, intoNote);
    editor_->picture = [this](const QVector<QImage> &images) { pictureMarkdown(images); };
    connect(checklistTab_, &QPushButton::clicked, this, [this] { setMarkdown(false); });
    connect(markdownTab_, &QPushButton::clicked, this, [this] { setMarkdown(true); });
    connect(tree_, &TodoTree::menuRequested, this, &TodoPanel::taskMenu, Qt::QueuedConnection);
    switcher_ = new TodoSwitcher(this);
    connect(picker_, &QToolButton::clicked, this, [this] { openSwitcher(TodoSwitcher::Mode::Open); });
    connect(back_, &QToolButton::clicked, this, [this] { showOverview(); });
    connect(switcher_, &TodoSwitcher::picked, this, [this](const QString &slug) {
        if (switcher_->mode() == TodoSwitcher::Mode::Target) {
            target_ = slug; updateTarget(); composer_->focus();
            return;
        }
        leaveNote();
        if (slug.isEmpty()) showOverview(); else showList(slug);
        present();
    });
    connect(switcher_, &TodoSwitcher::createRequested, this, &TodoPanel::create);
    connect(composer_, &TodoComposer::targetRequested, this, [this] { openSwitcher(TodoSwitcher::Mode::Target); });
    connect(tree_, &TodoTree::openRequested, this, [this](const QString &slug) { if (showList(slug)) present(); }, Qt::QueuedConnection);
    connect(tree_, &TodoTree::addRequested, this, [this](const QString &slug) { target_ = slug; updateTarget(); composer_->focus(); });
    connect(menu_, &QToolButton::clicked, this, &TodoPanel::actionMenu);
    connect(pin_, &QToolButton::toggled, this, [this](bool on) { pin_->setIcon(pinIcon(on)); });
    connect(composer_, &TodoComposer::submitted, this, &TodoPanel::add);
    // The tree's own events are still running when it reports; rebuild the rows afterwards.
    connect(tree_, &TodoTree::toggled, this, [this](QTreeWidgetItem *item) { toggle(item); }, Qt::QueuedConnection);
    connect(tree_, &TodoTree::removeRequested, this, [this](QTreeWidgetItem *item) { removeTask(item); }, Qt::QueuedConnection);
    connect(tree_, &TodoTree::moved, this, &TodoPanel::moveTask, Qt::QueuedConnection);
    connect(tree_, &TodoTree::renamed, this, &TodoPanel::renameTask);
    connect(tree_, &TodoTree::editingDone, this, [this] {
        if (stale_) refresh();
        if (!moreSubtasks_) return;
        const auto more = *moreSubtasks_;
        moreSubtasks_.reset();
        startSubtask(rowOf(more.slug, more.group, more.title, more.nth, more.done));
    }, Qt::QueuedConnection);
    connect(tree_, &TodoTree::typed, this, [this](const QString &text) {
        if (!composer_->isVisible()) return;
        composer_->focus(); composer_->input()->insertPlainText(text);
    });
    connect(tree_, &QTreeWidget::itemCollapsed, this, [this](QTreeWidgetItem *item) {
        if (loading_) return;
        if (item->data(0, TodoTree::KindRole).toInt() == TodoTree::Task) { item->setExpanded(true); return; } // Its subtasks stay.
        const auto key = item->data(0, TodoTree::SlugRole).toString() + '/' + item->data(0, TodoTree::GroupRole).toString();
        collapsed_.insert(key); expandedDone_.remove(key);
    });
    connect(tree_, &QTreeWidget::itemExpanded, this, [this](QTreeWidgetItem *item) {
        if (loading_ || item->data(0, TodoTree::KindRole).toInt() == TodoTree::Task) return;
        const auto key = item->data(0, TodoTree::SlugRole).toString() + '/' + item->data(0, TodoTree::GroupRole).toString();
        collapsed_.remove(key); expandedDone_.insert(key);
    });
    connect(action_, &QPushButton::clicked, this, [this] {
        if (noteConflicted_) { noteConflicted_ = noteDirty_ = false; reloadNote(); setStatus(tr("Reloaded")); statusTimer_.start(); }
        else if (conflicted_) { dirty_ = false; conflicted_ = false; loadMarkdown(); setStatus(tr("Reloaded")); statusTimer_.start(); }
        else undo();
    });
    connect(otherAction_, &QPushButton::clicked, this, [this] { // Keep mine.
        if (noteConflicted_) {
            noteConflicted_ = false;
            const auto document = store_.load(noteSlug_);
            const int line = locate(document, {noteSlug_, noteGroup_, noteTitle_, noteDone_, noteNth_});
            for (const auto &group : document.groups())
                for (const auto &task : group.tasks)
                    if (task.line == line) noteLoaded_ = task.body;
            saveNote();
            return;
        }
        conflicted_ = false;
        loaded_ = store_.read(list_); // What is being replaced is now the file as it is.
        flush();
    });
    connect(create_, &QPushButton::clicked, this, &TodoPanel::createForFolder);
    connect(join_, &QPushButton::clicked, this, &TodoPanel::joinFolder);
    connect(later_, &QToolButton::clicked, this, [this] { emit notNow(asked_.home()); });
    connect(never_, &QAction::triggered, this, [this] {
        store_.ignore(asked_.home());
        emit linked();
    });
    connect(linkFolder_, &QPushButton::clicked, this, [this] {
        modal_ = true;
        const auto folder = QFileDialog::getExistingDirectory(this, tr("Link folder"), QDir::homePath());
        modal_ = false;
        activateWindow();
        if (folder.isEmpty()) return;
        if (!store_.link(list_, folder)) report(tr("Could not link the folder."));
        showFolders(); emit changed(); emit linked();
    });
    connect(foldersBack_, &QPushButton::clicked, this, [this] { setPage(Lists); refresh(); });
    connect(nameOk_, &QPushButton::clicked, this, &TodoPanel::acceptName);
    connect(name_, &QLineEdit::returnPressed, this, &TodoPanel::acceptName);
    connect(nameCancel_, &QPushButton::clicked, this, [this] { setPage(Lists); refresh(); });
    const auto shortcut = [this](const QKeySequence &keys, auto slot) {
        auto *s = new QShortcut(keys, this);
        s->setContext(Qt::WidgetWithChildrenShortcut);
        connect(s, &QShortcut::activated, this, slot);
    };
    shortcut(QKeySequence("Ctrl+N"), [this] { if (pages_->currentIndex() == Lists) { setMarkdown(false); composer_->focus(); } });
    shortcut(QKeySequence(Qt::CTRL | Qt::Key_Tab), [this] { if (pages_->currentIndex() == Lists && !overview_) setMarkdown(!markdown_); });
    shortcut(QKeySequence("Ctrl+K"), [this] { if (pages_->currentIndex() != Note || saveNote()) openSwitcher(TodoSwitcher::Mode::Open); });
    shortcut(QKeySequence(Qt::ALT | Qt::Key_Left), [this] { if (pages_->currentIndex() == Lists && !overview_) showOverview(); });
    // The text fields keep their own undo; everywhere else Ctrl+Z takes back the last change to the files.
    shortcut(QKeySequence::Undo, [this] { undo(); });
    retranslate();
    refresh();
}

void TodoPanel::retranslate() {
    setWindowTitle(::Todo::tr("Todo"));
    setAccessibleName(::Todo::tr("Todo"));
    checklistTab_->setText(tr("Checklist")); markdownTab_->setText("Markdown");
    composer_->retranslate();
    editor_->setAccessibleName("Markdown");
    tree_->setAccessibleName(tr("Tasks"));
    pin_->setToolTip(tr("Keep open")); pin_->setAccessibleName(tr("Keep open"));
    menu_->setToolTip(tr("List options")); menu_->setAccessibleName(tr("List options"));
    back_->setText(QStringLiteral("← ") + tr("Overview"));
    back_->setToolTip(tr("Back to the overview (Alt+←)"));
    picker_->setToolTip(tr("Choose a list (Ctrl+K)"));
    retranslateOverview();
    linkFolder_->setText(tr("+ Link folder…"));
    foldersBack_->setText(tr("Back"));
    nameOk_->setText(tr("OK")); nameCancel_->setText(tr("Cancel"));
    note_->retranslate();
}
void TodoPanel::changeEvent(QEvent *event) {
    if (event->type() == QEvent::LanguageChange && picker_) {
        retranslate(); forgetUndo(); shown_.clear(); refresh();
    }
    // An outside click closes the panel unless pinned. Menus and dialogs of its own are not outside.
    if (event->type() == QEvent::ActivationChange && isVisible() && !isActiveWindow())
        QTimer::singleShot(0, this, [this] { closeIfOutside(true); });
    QWidget::changeEvent(event);
}
void TodoPanel::closeIfOutside(bool lookAgain) {
    auto *active = QApplication::activeWindow();
    const bool own = active && (active == this || active->parentWidget() == this);
    if (!isVisible() || pinned() || modal_ || own || isActiveWindow() || QApplication::activePopupWidget()) return;
    // While one of its own menus closes, activation can pass through no window at all before it
    // comes back to the panel. Only a panel that is still inactive a moment later was left.
    if (!active && lookAgain) {
        QTimer::singleShot(outsideGraceMs, this, [this] { closeIfOutside(false); });
        return;
    }
    close();
}
void TodoPanel::closeEvent(QCloseEvent *event) {
    flush();
    event->accept();
}
void TodoPanel::showEvent(QShowEvent *event) {
    QWidget::showEvent(event);
    emit visibilityChanged(true);
}
void TodoPanel::hideEvent(QHideEvent *event) {
    flush();
    QWidget::hideEvent(event);
    emit visibilityChanged(false);
}
void TodoPanel::keyPressEvent(QKeyEvent *event) {
    // Esc goes back a step at a time: from a note or another page, from a list to the overview, then away.
    if (event->key() == Qt::Key_Escape) {
        if (pages_->currentIndex() == Note) leaveNote();
        else if (pages_->currentIndex() != Lists) { setPage(Lists); refresh(); }
        else if (!overview_) showOverview();
        else close();
        return;
    }
    if (event->key() == Qt::Key_Backspace && pages_->currentIndex() == Lists && !overview_) { showOverview(); return; }
    QWidget::keyPressEvent(event);
}
void TodoPanel::paintEvent(QPaintEvent *) {
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing);
    painter.setPen(QPen(ink, 1.2)); painter.setBrush(paper);
    painter.drawRoundedRect(QRectF(rect()).adjusted(1, 1, -1, -1), 14, 14);
}
bool TodoPanel::pinned() const { return pin_->isChecked(); }
void TodoPanel::setPinned(bool pinned) { pin_->setChecked(pinned); }
void TodoPanel::present() {
    show(); raise(); activateWindow();
    if (pages_->currentIndex() == Note) note_->takeFocus();
    if (pages_->currentIndex() != Lists) return;
    if (markdown_) editor_->setFocus();
    else if (composer_->isVisibleTo(this)) composer_->focus();
    else tree_->setFocus();
}
void TodoPanel::place(const QRect &pet, const QVector<QRect> &screens) {
    QRect screen = screens.value(0, pet);
    for (const auto &area : screens) if (area.contains(pet.center())) { screen = area; break; }
    bound_ = screen.size() - QSize(screenMargin, screenMargin);
    {
        const QSignalBlocker placing(this); // It is being placed already.
        fit();
    }
    // Beside the pet, feet level, so that what the pet says still fits above it.
    int x = pet.left() - width() - 4;
    if (x < screen.left()) x = pet.right() + 4;
    x = qBound(screen.left(), x, qMax(screen.left(), screen.right() - width() + 1));
    const int y = qBound(screen.top(), pet.bottom() - height(), qMax(screen.top(), screen.bottom() - height() + 1));
    overlay::place(this, {x, y});
}

QString TodoPanel::nameOf(const QString &slug) const {
    return slug == todo::Store::inbox ? tr("Inbox") : store_.name(slug);
}
QString TodoPanel::shownName() const { return overview_ ? tr("Overview") : nameOf(list_); }
bool TodoPanel::showList(const QString &slug) {
    if (!overview_ && slug == list_) {
        noteRecentList(store_, slug);
        // Reopening keeps the note that was being read: a picture may be on its way from elsewhere.
        if (pages_->currentIndex() != Note) setPage(Lists);
        refresh();
        return true;
    }
    if (!flush()) return false; // The conflict is still on screen; nothing typed is dropped.
    if (overview_) overviewAt_ = mark();
    next_ = Mark();
    overview_ = false;
    list_ = slug;
    forgetUndo();
    shown_.clear(); loaded_.clear(); dirty_ = false;
    noteRecentList(store_, slug);
    setPage(Lists);
    if (markdown_) loadMarkdown();
    refresh();
    setStatus(markdown_ ? tr("%1 · saved").arg(list_ + ".md") : QString());
    return true;
}
bool TodoPanel::showOverview(bool top) {
    if (!flush()) return false;
    if (!overview_) {
        if (!composer_->isEmpty()) target_ = list_; // A draft stays aimed where it was written.
        setMarkdown(false);
        overview_ = true;
        next_ = overviewAt_;
        setStatus(QString());
    }
    if (top) {
        next_ = Mark();
        if (composer_->isEmpty()) target_ = session_.isEmpty() ? todo::Store::inbox : session_;
    }
    shown_.clear();
    setPage(Lists);
    refresh();
    return true;
}
void TodoPanel::setSession(const QString &list, const todo::Repo &ask) {
    if (list != session_) {
        session_ = list;
        // The target follows a new session, unless something is already being written.
        if (composer_->isEmpty()) target_ = list.isEmpty() ? todo::Store::inbox : list;
    }
    asked_ = ask;
    if (isVisible() && pages_->currentIndex() == Lists) refresh();
}
bool TodoPanel::asking() const {
    return overview_ && pages_->currentIndex() == Lists && session_.isEmpty() && !asked_.folder.isEmpty();
}
void TodoPanel::resume() {
    if (pages_->currentIndex() == Folders || pages_->currentIndex() == Naming) setPage(Lists);
    reload();
}
void TodoPanel::reveal(const QString &slug, const QString &title) {
    leaveNote();
    if (!showOverview()) return;
    urgent_ = false;
    collapsed_.remove(slug + '/');
    shown_.clear();
    refresh();
    for (auto *item : openRows()) {
        if (item->data(0, TodoTree::SlugRole).toString() != slug || item->data(0, TodoTree::TitleRole).toString() != title) continue;
        tree_->setCurrentItem(item);
        tree_->scrollToItem(item);
        tree_->setFocus();
        return;
    }
}
void TodoPanel::setPage(Page page) {
    pages_->setCurrentIndex(page);
    fit();
    updateHeader();
    if (page != Lists) setStatus(QString());
}
void TodoPanel::reload() {
    if (!overview_ && list_ != todo::Store::inbox && !QFileInfo::exists(store_.path(list_))) {
        // Its file is gone: deleted or merged elsewhere.
        bool listed = false;
        for (const auto &entry : store_.index().lists) listed = listed || entry.slug == list_;
        if (!listed && !noteDirty_) { dirty_ = conflicted_ = unexpanded_ = false; showOverview(); return; }
    }
    if (pages_->currentIndex() == Folders) { showFolders(); return; }
    refresh();
}
void TodoPanel::fit() {
    const auto limit = [this](QSize wanted) { return bound_.isValid() ? wanted.boundedTo(bound_) : wanted; };
    auto wanted = limit(usualSize);
    if (pages_->currentIndex() == Note && note_->hasPictureFiles()) wanted = limit(pictureSize).expandedTo(wanted);
    if (wanted == size()) return;
    setFixedSize(wanted);
    emit resized();
}
void TodoPanel::updateHeader() {
    const bool main = pages_->currentIndex() == Lists;
    back_->setVisible(main && !overview_);
    const auto name = shownName();
    picker_->setText(picker_->fontMetrics().elidedText(name, Qt::ElideRight, overview_ ? 240 : 150) + QStringLiteral("  ▾"));
    picker_->setAccessibleName(overview_ ? name : tr("List: %1").arg(name));
    menu_->setVisible(main && !overview_);
    checklistTab_->setVisible(!overview_);
    markdownTab_->setVisible(!overview_);
    updateTarget();
    composer_->refresh();
}
void TodoPanel::refresh() {
    if (target_ != todo::Store::inbox && store_.find(target_).isEmpty())
        target_ = session_.isEmpty() ? todo::Store::inbox : session_;
    updateHeader();
    updateStrip();
    if (pages_->currentIndex() == Note) { reloadNote(); return; }
    if (tree_->editing()) {
        stale_ = true;
        const auto *item = tree_->currentItem();
        if (item && locate(store_.load(refOf(item).slug), refOf(item)) < 0) {
            tree_->cancelEdit();
            setStatus(tr("The list just changed"));
            statusTimer_.start();
        }
        return;
    }
    stale_ = false;
    if (markdown_) {
        const auto data = store_.read(list_);
        if (data != loaded_) {
            if (dirty_) conflict();
            else loadMarkdown();
        }
        return;
    }
    rebuild();
}
TodoPanel::Mark TodoPanel::mark() const {
    Mark at;
    at.scroll = tree_->verticalScrollBar()->value();
    auto *current = tree_->currentItem();
    if (!current) return at;
    const int kind = current->data(0, TodoTree::KindRole).toInt();
    if (kind != TodoTree::Task && kind != TodoTree::Project && kind != TodoTree::Subtask) return at;
    const auto ref = refOf(current);
    at.kind = kind; at.slug = ref.slug; at.group = ref.group; at.title = ref.title; at.done = ref.done; at.nth = ref.nth;
    at.sub = ref.sub;
    if (kind == TodoTree::Task) at.row = openRows().indexOf(current);
    return at;
}
void TodoPanel::rebuild() {
    Documents documents;
    QByteArray all = (overview_ ? QStringLiteral("*") + session_ : list_).toUtf8();
    const auto read = [&](const QString &slug) {
        const auto data = store_.read(slug);
        all += slug.toUtf8() + '\0' + data + '\0';
        documents.append({slug, todo::Document(data)});
    };
    if (overview_) {
        for (const auto &entry : sortedLists()) {
            all += entry.name.toUtf8() + '\0';
            read(entry.slug);
        }
        read(todo::Store::inbox);
    } else read(list_);
    all += tr("Done").toUtf8(); // The headings' words are part of what is shown.
    const auto time = now();
    all += QByteArray::number(time.toSecsSinceEpoch() / 60); // So are the due labels, which follow the clock.
    int open = 0;
    for (const auto &[slug, document] : std::as_const(documents)) open += document.openCount();
    updateFilter(documents, time);
    if (urgent_) all += "urgent";
    updateNudge(urgent_ ? 0 : open); // It can be dismissed with the files as they were.
    if (all == shown_) return; // Keep the selection and the scroll position.
    shown_ = all;

    const Mark at = next_ ? *next_ : mark(); // Before clear(), which deletes the rows.
    next_.reset();
    loading_ = true;
    tree_->clear();
    doneMark_->hide(); banner_->hide();
    if (overview_) buildOverview(documents, time);
    else buildList(documents, time);
    loading_ = false;

    QTreeWidgetItem *reselect = nullptr;
    for (QTreeWidgetItemIterator it(tree_); *it && !reselect; ++it) {
        if ((*it)->data(0, TodoTree::KindRole).toInt() != at.kind) continue;
        const auto ref = refOf(*it);
        // Only where it was: following a ticked task into Done would unfold it.
        if (ref.slug == at.slug && (at.kind == TodoTree::Project || (ref.group == at.group && ref.title == at.title
                                    && ref.done == at.done && ref.nth == at.nth && ref.sub == at.sub)))
            reselect = *it;
    }
    // A task that left its place hands the selection to the one now there, so Space and Delete can go on.
    if (!reselect && at.row >= 0) {
        const auto rows = openRows();
        if (!rows.isEmpty()) reselect = rows.at(qMin(at.row, int(rows.size()) - 1));
    }
    if (reselect) tree_->setCurrentItem(reselect);
    tree_->doItemsLayout();
    tree_->verticalScrollBar()->setValue(at.scroll);
}
void TodoPanel::fillTask(QTreeWidgetItem *item, const QString &slug, const QString &group, const todo::Task &task, int nth,
                         const QDateTime &time) const {
    item->setText(0, task.title);
    item->setData(0, TodoTree::KindRole, TodoTree::Task);
    item->setData(0, TodoTree::SlugRole, slug); item->setData(0, TodoTree::GroupRole, group);
    item->setData(0, TodoTree::TitleRole, task.title); item->setData(0, TodoTree::DoneRole, task.done);
    item->setData(0, TodoTree::NthRole, nth);
    item->setData(0, TodoTree::TextRole, task.text);
    item->setData(0, TodoTree::NoteRole, task.note);
    auto [pictureCount, words] = preview(task.note);
    const auto counted = pictureCount == 1 ? tr("Picture") : tr("%1 pictures").arg(pictureCount);
    if (words.isEmpty()) words = pictureCount ? counted : QStringLiteral("…");
    else if (pictureCount > 1) words = QString("%1 · %2").arg(pictureCount).arg(words);
    item->setData(0, TodoTree::PreviewRole, task.note.isEmpty() ? QString() : words);
    item->setData(0, TodoTree::PicturesRole, pictureCount);
    const auto label = task.done ? QString() : dueLabel(task.due, time.date());
    item->setData(0, TodoTree::ImportantRole, !task.done && task.important);
    item->setData(0, TodoTree::DueRole, label);
    item->setData(0, TodoTree::UrgencyRole, task.due.overdue(time) ? TodoTree::Overdue
                  : task.due.date == time.date() ? TodoTree::Today : TodoTree::Later);
    const int subs = int(task.subtasks.size());
    item->setData(0, TodoTree::ProgressRole, subs ? QString("%1/%2").arg(task.subtasksDone()).arg(subs) : QString());
    item->setData(0, TodoTree::SubDoneRole, subs && task.subtasksDone() == subs);
    auto spoken = task.done ? tr("Done: %1").arg(task.title) : task.title;
    if (!task.done && task.important) spoken += ", " + tr("important");
    if (!label.isEmpty()) spoken += ", " + (task.due.overdue(time) ? tr("overdue: %1") : tr("due: %1")).arg(label);
    if (subs) spoken += ", " + tr("%1 of %2 subtasks done").arg(task.subtasksDone()).arg(subs);
    if (!task.note.isEmpty()) spoken += ", " + tr("has a note");
    if (pictureCount) spoken += ", " + counted;
    item->setData(0, Qt::AccessibleTextRole, spoken);
}
void TodoPanel::fillSubtasks(QTreeWidgetItem *item, const QString &slug, const QString &group, const todo::Task &task, int nth) const {
    if (task.done) return; // A finished task shows only how far its subtasks got.
    for (int i = 0; i < task.subtasks.size(); ++i) {
        const auto &sub = task.subtasks[i];
        auto *child = new QTreeWidgetItem(item);
        child->setText(0, sub.title);
        child->setData(0, TodoTree::KindRole, TodoTree::Subtask);
        child->setData(0, TodoTree::SlugRole, slug); child->setData(0, TodoTree::GroupRole, group);
        child->setData(0, TodoTree::TitleRole, task.title); child->setData(0, TodoTree::DoneRole, task.done);
        child->setData(0, TodoTree::NthRole, nth); child->setData(0, TodoTree::SubRole, i);
        child->setData(0, TodoTree::TextRole, sub.title); child->setData(0, TodoTree::SubDoneRole, sub.done);
        child->setData(0, Qt::AccessibleTextRole, (sub.done ? tr("Subtask done: %1") : tr("Subtask: %1")).arg(sub.title));
        child->setFlags(Qt::ItemIsEnabled | Qt::ItemIsSelectable);
    }
    item->setExpanded(true);
}
// A group's tasks: overdue, then due today, then important, then as the file has them, each with its place among
// the tasks of the same title and state. The file is not reordered, and Done stays in the order things were finished.
bool urgent(const todo::Task &task, const QDateTime &time) {
    return !task.done && (task.due.overdue(time) || (task.due.isValid() && task.due.date == time.date()) || task.important);
}
QVector<std::pair<todo::Task, int>> ordered(const todo::Group &group, const QDateTime &time) {
    const auto rank = [&](const todo::Task &task) {
        if (task.done) return 3;
        if (task.due.overdue(time)) return 0;
        if (task.due.isValid() && task.due.date == time.date()) return 1;
        return task.important ? 2 : 3;
    };
    QVector<std::pair<todo::Task, int>> rows;
    QHash<QString, int> seen;
    for (const auto &task : group.tasks) rows.append({task, seen[(task.done ? "x" : " ") + task.title]++});
    if (!group.done)
        std::stable_sort(rows.begin(), rows.end(), [&](const auto &a, const auto &b) { return rank(a.first) < rank(b.first); });
    return rows;
}
void TodoPanel::buildList(const Documents &documents, const QDateTime &time) {
    const auto &[slug, document] = documents.first();
    for (const auto &group : document.groups()) {
        QTreeWidgetItem *parent = nullptr;
        if (group.heading >= 0) {
            parent = new QTreeWidgetItem(tree_);
            parent->setText(0, group.done ? tr("Done") : group.name);
            parent->setData(0, TodoTree::KindRole, TodoTree::Heading);
            parent->setData(0, TodoTree::SlugRole, slug); parent->setData(0, TodoTree::GroupRole, group.name);
            parent->setData(0, TodoTree::HeaderRole, true); parent->setData(0, TodoTree::CountRole, int(group.tasks.size()));
            parent->setFlags(Qt::ItemIsEnabled | Qt::ItemIsSelectable | Qt::ItemIsDropEnabled);
        }
        for (const auto &[task, nth] : ordered(group, time)) {
            auto *item = parent ? new QTreeWidgetItem(parent) : new QTreeWidgetItem(tree_);
            fillTask(item, slug, group.name, task, nth, time);
            item->setFlags(Qt::ItemIsEnabled | Qt::ItemIsSelectable | Qt::ItemIsDragEnabled);
            fillSubtasks(item, slug, group.name, task, nth);
        }
        if (parent) parent->setExpanded(group.done ? expandedDone_.contains(slug + '/' + group.name)
                                                   : !collapsed_.contains(slug + '/' + group.name));
    }
}
QVector<QTreeWidgetItem *> TodoPanel::openRows() const {
    QVector<QTreeWidgetItem *> rows;
    for (QTreeWidgetItemIterator it(tree_); *it; ++it)
        if (!(*it)->data(0, TodoTree::HeaderRole).toBool() && !(*it)->data(0, TodoTree::DoneRole).toBool()
            && (*it)->data(0, TodoTree::KindRole).toInt() != TodoTree::Subtask) rows.append(*it);
    return rows;
}
void TodoPanel::add() {
    if (composer_->isEmpty()) return;
    const auto slug = overview_ ? target_ : list_;
    const auto complain = [this](const QString &what) { setStatus(what); statusTimer_.start(); };
    if (composer_->title().isEmpty()) { complain(tr("Write what the task is first.")); return; }
    if (composer_->timeUnreadable()) { complain(tr("Write the time like 15:00 or 9am.")); return; }
    const auto text = composer_->taskText();
    const auto images = composer_->pictures();
    todo::Undo filed, undo;
    const auto links = file(slug, todo::tokens(text).title, images, &filed);
    if (links.size() != images.size()) { store_.undo(filed); return; } // Already said why.
    const auto note = (QStringList{composer_->note()} + links).join('\n'); // Blank ends are dropped.
    if (!store_.edit(slug, [&](todo::Document &document) { return document.add(text, note); }, &undo)) {
        store_.undo(filed);
        report(tr("Could not add the task."));
        return;
    }
    composer_->clear();
    undo.files += filed.files;
    remember(undo, overview_ ? tr("Added to %1").arg(nameOf(slug)) : QString());
    if (overview_) {
        collapsed_.remove(slug + '/');
        // The filter gives way when it would hide what was just added.
        const auto parts = todo::tokens(text);
        const auto time = now();
        if (!parts.important && !parts.due.overdue(time) && parts.due.date != time.date()) urgent_ = false;
    }
    refresh(); emit changed(); emit added();
    if (!overview_) return;
    // The new task, the last of its title in the group it went to, is selected and in view.
    const auto title = todo::tokens(text).title;
    QTreeWidgetItem *added = nullptr;
    for (auto *item : openRows())
        if (item->data(0, TodoTree::SlugRole).toString() == slug && item->data(0, TodoTree::TitleRole).toString() == title
            && (!added || item->data(0, TodoTree::NthRole).toInt() > added->data(0, TodoTree::NthRole).toInt()))
            added = item;
    if (added) { tree_->setCurrentItem(added); tree_->scrollToItem(added); }
}
void TodoPanel::toggle(QTreeWidgetItem *item) {
    if (item->data(0, TodoTree::KindRole).toInt() == TodoTree::Subtask) { toggleSubtask(item); return; }
    const auto ref = refOf(item);
    const bool done = !ref.done;
    todo::Undo undo;
    int left = 0;
    const bool changedFile = store_.edit(ref.slug, [&](todo::Document &document) {
        const int line = locate(document, ref);
        if (line < 0 || !document.setDone(line, done, now().date())) return false;
        left = document.openCount();
        return true;
    }, &undo);
    if (!changedFile) { report(tr("Could not change the task.")); return; }
    remember(undo, done ? tr("Moved to Done") : QString(), done);
    refresh(); emit changed();
    if (done) emit ticked(left);
    else emit unticked();
}
void TodoPanel::removeTask(QTreeWidgetItem *item) {
    if (item->data(0, TodoTree::KindRole).toInt() == TodoTree::Subtask) { removeSubtask(item); return; }
    const auto ref = refOf(item);
    todo::Undo undo;
    if (!store_.removeTask(ref.slug, [&](const todo::Document &document) { return locate(document, ref); }, &undo)) {
        report(tr("Could not delete the task."));
        return;
    }
    remember(undo, tr("Task deleted"));
    refresh(); emit changed();
}
void TodoPanel::renameTask(QTreeWidgetItem *item, const QString &text) {
    if (item->data(0, TodoTree::KindRole).toInt() == TodoTree::Subtask) { renameSubtask(item, text); return; }
    const auto ref = refOf(item);
    const auto before = item->data(0, TodoTree::TextRole).toString();
    if (text.trimmed().isEmpty() || text.trimmed() == before) return;
    const auto entered = todo::expandShorthands(text, now());
    if (todo::canonical(entered.trimmed()) == todo::canonical(before)) return;
    todo::Undo undo;
    if (!store_.edit(ref.slug, [&](todo::Document &document) {
            const int line = locate(document, ref);
            return line >= 0 && document.rename(line, entered);
        }, &undo)) { report(tr("Could not change the task.")); return; }
    remember(undo, {});
    stale_ = true; // Rebuilt once the editor has closed.
    emit changed();
}
QTreeWidgetItem *TodoPanel::rowOf(const QString &slug, const QString &group, const QString &title, int nth, bool done) const {
    for (QTreeWidgetItemIterator it(tree_); *it; ++it) {
        if ((*it)->data(0, TodoTree::KindRole).toInt() != TodoTree::Task) continue;
        const auto ref = refOf(*it);
        if (ref.slug == slug && ref.group == group && ref.title == title && ref.nth == nth && ref.done == done) return *it;
    }
    return nullptr;
}
// A row for a subtask that is not in the file yet, open for typing; the rows are built again once it is saved or given up.
void TodoPanel::startSubtask(QTreeWidgetItem *task) {
    if (!task || task->data(0, TodoTree::KindRole).toInt() != TodoTree::Task || task->data(0, TodoTree::DoneRole).toBool()) return;
    const auto ref = refOf(task);
    auto *child = new QTreeWidgetItem(task);
    child->setData(0, TodoTree::KindRole, TodoTree::Subtask);
    child->setData(0, TodoTree::SlugRole, ref.slug); child->setData(0, TodoTree::GroupRole, ref.group);
    child->setData(0, TodoTree::TitleRole, ref.title); child->setData(0, TodoTree::DoneRole, false);
    child->setData(0, TodoTree::NthRole, ref.nth); child->setData(0, TodoTree::SubRole, -2);
    child->setData(0, TodoTree::TextRole, QString()); child->setData(0, TodoTree::SubDoneRole, false);
    child->setFlags(Qt::ItemIsEnabled | Qt::ItemIsSelectable | Qt::ItemIsEditable);
    task->setExpanded(true);
    stale_ = true; shown_.clear(); // Whatever ends the typing rebuilds the rows, which drops this one if it stayed empty.
    tree_->scrollToItem(child);
    tree_->edit(child);
}
void TodoPanel::toggleSubtask(QTreeWidgetItem *item) {
    const auto ref = refOf(item);
    const auto words = item->data(0, TodoTree::TextRole).toString();
    const bool done = !item->data(0, TodoTree::SubDoneRole).toBool();
    todo::Undo undo;
    if (!store_.edit(ref.slug, [&](todo::Document &document) {
            const int line = locateSub(document, ref, words);
            return line >= 0 && document.setSubtaskDone(line, done, now().date());
        }, &undo)) { report(tr("Could not change the task.")); return; }
    remember(undo, {});
    refresh(); emit changed();
}
void TodoPanel::removeSubtask(QTreeWidgetItem *item) {
    const auto ref = refOf(item);
    const auto words = item->data(0, TodoTree::TextRole).toString();
    if (ref.sub < 0) return; // Not written yet.
    todo::Undo undo;
    if (!store_.edit(ref.slug, [&](todo::Document &document) {
            const int line = locateSub(document, ref, words);
            return line >= 0 && document.removeSubtask(line);
        }, &undo)) { report(tr("Could not change the task.")); return; }
    remember(undo, tr("Subtask deleted"));
    refresh(); emit changed();
}
// New words add a subtask under the task, and the box stays open for the next, until it is left empty.
void TodoPanel::renameSubtask(QTreeWidgetItem *item, const QString &text) {
    const auto ref = refOf(item);
    const auto before = item->data(0, TodoTree::TextRole).toString();
    const auto words = text.simplified();
    if (words.isEmpty() || words == before) return;
    todo::Undo undo;
    if (ref.sub == -2) {
        if (!store_.edit(ref.slug, [&](todo::Document &document) {
                const int line = locate(document, ref);
                return line >= 0 && document.addSubtask(line, words);
            }, &undo)) { report(tr("Could not change the task.")); return; }
        moreSubtasks_ = More{ref.slug, ref.group, ref.title, ref.nth, ref.done};
    } else if (!store_.edit(ref.slug, [&](todo::Document &document) {
                   const int line = locateSub(document, ref, before);
                   return line >= 0 && document.renameSubtask(line, words);
               }, &undo)) { report(tr("Could not change the task.")); return; }
    remember(undo, {});
    stale_ = true; shown_.clear(); // Rebuilt once the editor has closed.
    emit changed();
}
void TodoPanel::moveTask(QTreeWidgetItem *item, QTreeWidgetItem *target, bool below) {
    const auto ref = refOf(item);
    if (overview_ || target->data(0, TodoTree::SlugRole).toString() != ref.slug) return;
    const auto groupName = target->data(0, TodoTree::GroupRole).toString();
    const bool header = target->data(0, TodoTree::HeaderRole).toBool();
    const auto targetRef = refOf(target);
    todo::Undo undo;
    bool done = ref.done;
    int left = 0;
    if (!store_.edit(ref.slug, [&](todo::Document &document) {
            const int line = locate(document, ref);
            int group = -1;
            for (int i = 0; i < document.groups().size(); ++i)
                if (document.groups()[i].name == groupName) { group = i; break; }
            if (line < 0 || group < 0) return false;
            int before = -1; // The end of the group, for a drop on its heading.
            if (!header) {
                const int at = locate(document, targetRef);
                const auto &tasks = document.groups()[group].tasks;
                for (int i = 0; i < tasks.size(); ++i)
                    if (tasks[i].line == at) before = below ? i + 1 : i;
                if (before >= tasks.size()) before = -1;
            }
            // Into Done ticks, out of it unticks.
            done = document.groups()[group].done || (ref.done && ref.group.compare("Done", Qt::CaseInsensitive) != 0);
            if (!document.move(line, group, before, now().date())) return false;
            left = document.openCount();
            return true;
        }, &undo)) return;
    remember(undo, {}, done && !ref.done);
    refresh(); emit changed();
    if (done == ref.done) return;
    if (done) emit ticked(left);
    else emit unticked();
}

// Every change of the panel can be taken back with Ctrl+Z; the footer offers it for the ones that hide a task.
void TodoPanel::remember(const todo::Undo &undo, const QString &message, bool tick) {
    undos_.append({undo, tick});
    if (undos_.size() > maxUndos) undos_.removeFirst();
    if (message.isEmpty()) setStatus(QString());
    else { setStatus(message, tr("Undo")); statusTimer_.start(); }
}
void TodoPanel::forgetUndo() { statusTimer_.stop(); setStatus(QString()); }
bool TodoPanel::undo() {
    if (undos_.isEmpty()) return false;
    const auto [last, tick] = undos_.takeLast();
    setStatus(QString());
    if (!store_.undo(last)) {
        undos_.clear();
        report(tr("Cannot undo: the list changed since."));
        return false;
    }
    refresh(); emit changed(); emit linked();
    if (tick) emit unticked();
    return true;
}
void TodoPanel::setStatus(const QString &text, const QString &action, const QString &other) {
    status_->setText(text);
    action_->setText(action); action_->setVisible(!action.isEmpty());
    otherAction_->setText(other); otherAction_->setVisible(!other.isEmpty());
}
void TodoPanel::report(const QString &what) {
    shown_.clear(); // Whatever the rows show may be out of date.
    refresh();
    setStatus(what);
    statusTimer_.start();
}

void TodoPanel::setMarkdown(bool markdown) {
    if (markdown && overview_) markdown = false;
    if (!markdown && markdown_ && !flush()) markdown = true; // Unsaved text stays on screen.
    const bool changedView = markdown != markdown_;
    markdown_ = markdown;
    checklistTab_->setChecked(!markdown); markdownTab_->setChecked(markdown);
    views_->setCurrentIndex(markdown ? 1 : 0);
    if (!changedView) return;
    undos_.clear(); forgetUndo();
    if (markdown) {
        loaded_.clear();
        loadMarkdown();
        setStatus(tr("%1 · saved").arg(list_ + ".md"));
        editor_->setFocus();
    } else {
        shown_.clear();
        refresh();
    }
}
void TodoPanel::loadMarkdown() {
    loaded_ = typedSince_ = store_.read(list_);
    auto data = loaded_;
    bom_ = data.startsWith("\xef\xbb\xbf");
    if (bom_) data.remove(0, 3);
    crlf_ = data.contains("\r\n");
    QStringDecoder decoder(QStringDecoder::Utf8);
    const QString text = decoder(data);
    const int cursor = editor_->textCursor().position();
    loading_ = true;
    // Bytes that are not UTF-8 would not survive the trip back.
    editor_->setReadOnly(decoder.hasError());
    editor_->setPlainText(QString(text).replace("\r\n", "\n"));
    auto moved = editor_->textCursor();
    moved.setPosition(qMin(cursor, editor_->document()->characterCount() - 1));
    editor_->setTextCursor(moved);
    loading_ = false;
    dirty_ = conflicted_ = unexpanded_ = false;
    saveTimer_.stop();
}
// Only lines the user wrote or changed: a shorthand that came with the file from elsewhere is left as it is.
void TodoPanel::expandTyped(bool all) {
    QSet<QByteArray> known;
    const todo::Document before(typedSince_);
    for (int i = 0; i < before.lineCount(); ++i) known.insert(before.lineText(i));
    todo::Document typed(editor_->toPlainText().toUtf8());
    const int cursor = all ? -1 : editor_->textCursor().blockNumber();
    if (!typed.expand(now(), [&](int line) { return line != cursor && !known.contains(typed.lineText(line)); })) return;
    // Change just those lines, so that the cursor and the editor's own undo stay.
    loading_ = true;
    for (int i = 0; i < typed.lineCount(); ++i) {
        const auto block = editor_->document()->findBlockByNumber(i);
        const auto line = QString::fromUtf8(typed.lineText(i));
        if (!block.isValid() || block.text() == line) continue;
        QTextCursor change(block);
        change.movePosition(QTextCursor::EndOfBlock, QTextCursor::KeepAnchor);
        change.insertText(line);
    }
    loading_ = false;
}
bool TodoPanel::flush(bool all) {
    saveTimer_.stop();
    if (noteDirty_) return saveNote();
    // Closing or switching views also converts what was left on the cursor's line.
    if (unexpanded_ && !dirty_ && store_.read(list_) != loaded_) unexpanded_ = false; // Changed since: not ours to redo.
    if (!dirty_ && !(all && unexpanded_)) return true;
    if (conflicted_) return false;
    if (!editor_->isReadOnly()) expandTyped(all);
    const auto typing = editor_->textCursor().block().text();
    unexpanded_ = !all && todo::expandShorthands(typing, now()) != typing;
    auto text = editor_->toPlainText();
    if (crlf_) text.replace('\n', "\r\n");
    const auto data = (bom_ ? QByteArray("\xef\xbb\xbf") : QByteArray()) + text.toUtf8();
    if (!store_.write(list_, data, &loaded_)) {
        if (store_.error().isEmpty()) conflict();
        else setStatus(tr("Could not save: %1").arg(store_.error()));
        return false;
    }
    loaded_ = data; dirty_ = false;
    if (all) typedSince_ = data;
    undos_.clear();
    setStatus(tr("%1 · saved").arg(list_ + ".md"));
    emit changed();
    return true;
}
void TodoPanel::conflict() {
    conflicted_ = true;
    saveTimer_.stop(); statusTimer_.stop();
    setStatus(tr("Changed outside Agent Pet"), tr("Reload"), tr("Keep mine"));
}
void TodoPanel::stashUnsaved() {
    if (flush() || (!dirty_ && !noteDirty_)) return;
    QDir().mkpath(store_.folder() + "/archive");
    QSaveFile file(store_.folder() + "/archive/" + (noteDirty_ ? noteSlug_ : list_) + "-unsaved.md");
    const auto text = noteDirty_ ? "- [ ] " + noteTitle_ + "\n  " + note_->note().replace('\n', "\n  ") + "\n"
                                 : editor_->toPlainText();
    if (file.open(QIODevice::WriteOnly)) { file.write(text.toUtf8()); file.commit(); }
}

static const todo::Task *taskAt(const todo::Document &document, int line) {
    for (const auto &group : document.groups())
        for (const auto &task : group.tasks)
            if (task.line == line) return &task;
    return nullptr;
}
// The task the note page is about: where it was, or the only one of its title wherever it went.
static int locateNoted(const todo::Document &document, const Ref &ref) {
    const int line = locate(document, ref);
    if (line >= 0) return line;
    int found = -1, count = 0;
    for (const auto &group : document.groups())
        for (const auto &task : group.tasks)
            if (task.title == ref.title) { found = task.line; ++count; }
    return count == 1 ? found : -1;
}
void TodoPanel::openNote(QTreeWidgetItem *item) {
    const auto ref = refOf(item);
    const auto document = store_.load(ref.slug);
    const auto *task = taskAt(document, locate(document, ref));
    if (!task) { report(tr("Could not change the task.")); return; }
    noteSlug_ = ref.slug; noteGroup_ = ref.group; noteTitle_ = ref.title; noteDone_ = ref.done; noteNth_ = ref.nth;
    noteLoaded_ = task->body;
    noteDirty_ = noteConflicted_ = false;
    forgetUndo();
    note_->open(task->title, task->body, store_.folder()); // Before the page is up, so that the editor keeps focus.
    setPage(Note);
    note_->takeFocus();
}
bool TodoPanel::saveNote() {
    saveTimer_.stop();
    if (!noteDirty_) return true;
    if (noteConflicted_) return false;
    const Ref ref{noteSlug_, noteGroup_, noteTitle_, noteDone_, noteNth_};
    const auto words = todo::Document::tidyNote(note_->note());
    bool same = false;
    const bool written = store_.edit(noteSlug_, [&](todo::Document &document) {
        const auto *task = taskAt(document, locateNoted(document, ref));
        if (!task) return false;
        if (task->note == words) { same = true; return false; }
        return task->body == noteLoaded_ && document.setNote(task->line, words);
    });
    if (!written && !same) {
        if (!store_.error().isEmpty()) { setStatus(tr("Could not save: %1").arg(store_.error())); return false; }
        noteConflicted_ = true;
        statusTimer_.stop();
        setStatus(tr("Changed outside Agent Pet"), tr("Reload"), tr("Keep mine"));
        return false;
    }
    noteLoaded_ = words; noteDirty_ = false;
    if (written) { undos_.clear(); emit changed(); }
    return true;
}
void TodoPanel::reloadNote() {
    const auto document = store_.load(noteSlug_);
    const auto *task = taskAt(document, locateNoted(document, {noteSlug_, noteGroup_, noteTitle_, noteDone_, noteNth_}));
    if (!task) {
        if (!noteDirty_) { setPage(Lists); reload(); return; }
        // Nowhere to put what was typed: keep it beside the lists rather than drop it.
        noteConflicted_ = true;
        stashUnsaved();
        noteConflicted_ = noteDirty_ = false;
        setPage(Lists); shown_.clear(); reload();
        setStatus(tr("The task is gone; your note is in the archive."));
        statusTimer_.start();
        return;
    }
    if (task->body == noteLoaded_) return;
    if (noteDirty_) {
        if (noteConflicted_) return;
        noteConflicted_ = true;
        saveTimer_.stop();
        setStatus(tr("Changed outside Agent Pet"), tr("Reload"), tr("Keep mine"));
        return;
    }
    noteLoaded_ = task->body;
    note_->setNote(task->body);
}
void TodoPanel::leaveNote() {
    if (pages_->currentIndex() != Note || !saveNote()) return; // A conflict is answered first.
    setPage(Lists);
    shown_.clear();
    refresh();
    tree_->setFocus();
}
QStringList TodoPanel::file(const QString &slug, const QString &title, const QVector<QImage> &images, todo::Undo *undo) {
    QStringList links;
    for (const auto &image : images) {
        const auto path = store_.addImage(slug, title, encodePicture(image), undo);
        if (path.isEmpty()) { setStatus(tr("Could not add the picture.")); statusTimer_.start(); break; }
        links << todo::imageLink(path);
    }
    return links;
}
void TodoPanel::attach(QTreeWidgetItem *item, const QVector<QImage> &images) {
    const auto ref = refOf(item);
    todo::Undo filed, undo;
    const auto links = file(ref.slug, ref.title, images, &filed);
    if (links.isEmpty()) return;
    if (!store_.edit(ref.slug, [&](todo::Document &document) {
            const auto *task = taskAt(document, locate(document, ref));
            return task && document.setNote(task->line, (task->body.isEmpty() ? QString() : task->body + '\n') + links.join('\n'));
        }, &undo)) {
        store_.undo(filed);
        report(tr("Could not add the picture."));
        return;
    }
    undo.files += filed.files;
    remember(undo, tr("Picture added"));
    refresh(); emit changed();
}
void TodoPanel::pictureMarkdown(const QVector<QImage> &images) {
    // The picture joins the note of the task the cursor is in, and takes its name.
    const todo::Document document(editor_->toPlainText().toUtf8());
    const int cursor = editor_->textCursor().blockNumber();
    QString title, indent;
    for (const auto &group : document.groups())
        for (const auto &task : group.tasks)
            if (cursor >= task.line && cursor < task.line + task.lines) { title = task.title; indent = "  "; }
    for (const auto &link : file(list_, title, images)) {
        auto at = editor_->textCursor();
        const bool blank = at.block().text().trimmed().isEmpty();
        if (blank) { at.movePosition(QTextCursor::StartOfBlock); at.movePosition(QTextCursor::EndOfBlock, QTextCursor::KeepAnchor); }
        else at.movePosition(QTextCursor::EndOfBlock);
        at.insertText((blank ? QString() : QStringLiteral("\n")) + indent + link);
        editor_->setTextCursor(at);
    }
}
void TodoPanel::cleanImages() {
    todo::Undo undo;
    const int count = store_.cleanImages(&undo);
    if (!count) { setStatus(tr("No unused pictures")); statusTimer_.start(); return; }
    remember(undo, count == 1 ? tr("1 picture removed") : tr("%1 pictures removed").arg(count));
}

void TodoPanel::actionMenu() {
    if (overview_ || !flush()) return;
    const bool named = list_ != todo::Store::inbox;
    QMenu menu(this);
    auto *clear = menu.addAction(tr("Clear done"));
    bool anyDone = false;
    for (const auto &group : store_.load(list_).groups()) anyDone = anyDone || group.done;
    clear->setEnabled(anyDone);
    auto *folders = named ? menu.addAction(tr("Linked folders…")) : nullptr;
    auto *rename = named ? menu.addAction(tr("Rename…")) : nullptr;
    QMenu *mergeInto = named ? menu.addMenu(tr("Merge into…")) : nullptr;
    if (mergeInto) {
        for (const auto &entry : store_.index().lists)
            if (entry.slug != list_) mergeInto->addAction(entry.name)->setData(entry.slug);
        mergeInto->addAction(tr("Inbox"))->setData(todo::Store::inbox);
    }
    auto *remove = named ? menu.addAction(tr("Delete list")) : nullptr;
    menu.addSeparator();
    auto *openFolder = menu.addAction(tr("Open folder"));
    auto *openEditor = menu.addAction(tr("Open in editor"));
    auto *clean = menu.addAction(tr("Clean up pictures"));
    const auto *chosen = menu.exec(menu_->mapToGlobal(menu_->rect().bottomLeft()));
    if (!chosen) return;
    todo::Undo undo;
    if (chosen == clear) {
        if (!store_.clearDone(list_, &undo)) { report(tr("Could not clear the done tasks.")); return; }
        remember(undo, tr("Done tasks archived"));
        if (markdown_) loadMarkdown();
        refresh(); emit changed();
    } else if (chosen == folders) showFolders();
    else if (chosen == rename) askName(Name::Rename);
    else if (chosen == remove) {
        const auto slug = list_;
        if (!store_.remove(slug, &undo)) { report(tr("Could not delete the list.")); return; }
        showOverview();
        remember(undo, tr("List moved to the archive"));
        emit changed(); emit linked();
    } else if (chosen == clean) cleanImages();
    else if (chosen == openFolder) {
        QDir().mkpath(store_.folder());
        openFile(store_.folder());
    } else if (chosen == openEditor) {
        if (!QFileInfo::exists(store_.path(list_))) store_.write(list_, store_.read(list_));
        openFile(store_.path(list_));
    } else if (mergeInto && chosen->parent() == mergeInto) {
        const auto into = chosen->data().toString();
        if (!store_.merge(list_, into, &undo)) { report(tr("Could not merge the lists.")); return; }
        showList(into);
        remember(undo, tr("Lists merged"));
        emit changed(); emit linked();
    }
}
void TodoPanel::showFolders() {
    todo::ListInfo info;
    for (const auto &entry : store_.index().lists) if (entry.slug == list_) info = entry;
    foldersTitle_->setText(tr("%1 · Linked folders").arg(nameOf(list_)));
    while (auto *item = folderRows_->takeAt(0)) {
        if (auto *widget = item->widget()) { widget->hide(); widget->deleteLater(); }
        delete item;
    }
    const auto row = [this](const QString &text, auto unlink) {
        auto *widget = new QWidget;
        auto *layout = new QHBoxLayout(widget); layout->setContentsMargins(0, 0, 0, 0);
        auto *label = new QLabel(widget); label->setTextFormat(Qt::PlainText); label->setToolTip(text);
        label->setText(label->fontMetrics().elidedText(text, Qt::ElideMiddle, 240));
        auto *remove = new QToolButton(widget); remove->setText(QStringLiteral("✕"));
        remove->setToolTip(tr("Unlink")); remove->setAccessibleName(tr("Unlink %1").arg(text));
        layout->addWidget(label, 1); layout->addWidget(remove);
        connect(remove, &QToolButton::clicked, this, [this, unlink] {
            unlink(); showFolders(); emit linked();
        }, Qt::QueuedConnection);
        folderRows_->addWidget(widget);
    };
    for (const auto &folder : std::as_const(info.folders))
        row(QDir::toNativeSeparators(folder), [this, folder] { store_.unlinkFolder(list_, folder); });
    if (!info.remote.isEmpty()) row("origin: " + info.remote, [this] { store_.unlinkRemote(list_); });
    if (info.folders.isEmpty() && info.remote.isEmpty()) {
        auto *none = new QLabel(tr("No folders yet. Sessions in a linked folder use this list."));
        none->setWordWrap(true);
        folderRows_->addWidget(none);
    }
    setPage(Folders);
}
void TodoPanel::askName(Name purpose) {
    if (!flush()) return;
    naming_ = purpose;
    nameLabel_->setText(purpose == Name::New ? tr("Name of the new list") : tr("New name of the list"));
    name_->setText(purpose == Name::New ? QString() : nameOf(list_));
    setPage(Naming);
    name_->setFocus(); name_->selectAll();
}
void TodoPanel::acceptName() {
    const auto name = name_->text().simplified();
    if (name.isEmpty()) return;
    if (naming_ == Name::New) {
        const auto slug = store_.create(name);
        if (slug.isEmpty()) { report(tr("Could not create the list.")); return; }
        setPage(Lists); showList(slug);
    } else {
        if (!store_.rename(list_, name)) report(tr("Could not rename the list."));
        setPage(Lists); shown_.clear(); refresh();
    }
    composer_->focus();
    emit changed(); emit linked();
}
}
