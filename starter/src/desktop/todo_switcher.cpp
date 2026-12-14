#include "todo_switcher.h"
#include "todo/projects.h"
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QPainter>
#include <QStyledItemDelegate>
#include <QVBoxLayout>
#include <algorithm>

namespace pet {
namespace {
enum Role { KindRole = Qt::UserRole, SlugRole, DetailRole, OpenRole, OverdueRole, CurrentRole };
enum Kind { Section, Overview, List, NewList, Nothing };
constexpr int tile = 28, maxHeight = 360;

// Two letters for a list's tile: of its first two words, else its first two.
QString initials(const QString &name) {
    const auto words = name.split(QRegularExpression("[\\s\\-_./]+"), Qt::SkipEmptyParts);
    const auto letters = words.size() > 1 ? words[0].left(1) + words[1].left(1) : words.value(0, name).left(2);
    return letters.toUpper();
}
// How well a list answers a search: by the start of its name, then the start of a word, then anywhere. -1: not.
int rank(const TodoSwitcher::Entry &entry, const QString &wanted) {
    const auto name = todo::foldForSearch(entry.name);
    if (name.startsWith(wanted)) return 0;
    int best = -1;
    for (const auto &field : QStringList{entry.name, entry.slug} + entry.folders) {
        const auto text = todo::foldForSearch(field);
        for (int at = text.indexOf(wanted); at >= 0; at = text.indexOf(wanted, at + 1)) {
            if (at == 0 || !text[at - 1].isLetterOrNumber()) return 1;
            best = 2;
        }
    }
    return best;
}
class SwitcherDelegate : public QStyledItemDelegate {
public:
    using QStyledItemDelegate::QStyledItemDelegate;
    QSize sizeHint(const QStyleOptionViewItem &option, const QModelIndex &index) const override {
        const int line = option.fontMetrics.height();
        switch (index.data(KindRole).toInt()) {
        case Section: return {100, line + 6};
        case List: return {100, qMax(tile, 2 * line) + 6};
        default: return {100, line + 14};
        }
    }
    void paint(QPainter *painter, const QStyleOptionViewItem &option, const QModelIndex &index) const override {
        const QColor ink("#453324"), muted("#7a6450"), soft("#f3e3c3"), late("#9a4a00");
        static const QColor tiles[] = {"#f3dcb0", "#f6d3c4", "#e9e0b0", "#dfe5c4", "#ecd9d0", "#e6d8bd"};
        painter->save();
        painter->setRenderHint(QPainter::Antialiasing);
        const QRect row = option.rect;
        const int kind = index.data(KindRole).toInt();
        if (option.state & QStyle::State_Selected) {
            painter->setPen(Qt::NoPen); painter->setBrush(soft);
            painter->drawRoundedRect(row.adjusted(0, 1, 0, -1), 8, 8);
        }
        auto font = option.font;
        auto small = option.font;
        if (small.pointSizeF() > 0) small.setPointSizeF(small.pointSizeF() * 0.85);
        const auto text = index.data(Qt::DisplayRole).toString();
        if (kind == Section) {
            small.setBold(true);
            painter->setFont(small); painter->setPen(muted);
            painter->drawText(row.adjusted(6, 0, -6, 0), Qt::AlignLeft | Qt::AlignBottom, text.toUpper());
        } else if (kind == List) {
            const QRectF square(row.left() + 6, row.center().y() - tile / 2.0 + 0.5, tile, tile);
            const auto slug = index.data(SlugRole).toString().toUtf8();
            painter->setPen(Qt::NoPen); painter->setBrush(tiles[qChecksum(slug) % std::size(tiles)]);
            painter->drawRoundedRect(square, 7, 7);
            small.setBold(true); painter->setFont(small); painter->setPen(ink);
            painter->drawText(square, Qt::AlignCenter, initials(text));
            const bool here = index.data(CurrentRole).toBool();
            const int count = index.data(OpenRole).toInt();
            int right = row.right() - 8;
            font.setBold(true); painter->setFont(font);
            painter->setPen(index.data(OverdueRole).toBool() ? late : ink);
            const auto number = QString::number(count);
            painter->drawText(QRect(right - 30, row.top(), 30, row.height()), Qt::AlignRight | Qt::AlignVCenter, number);
            right -= 34;
            if (here) {
                painter->setPen(ink);
                painter->drawText(QRect(right - 16, row.top(), 16, row.height()), Qt::AlignCenter, QStringLiteral("✓"));
                right -= 20;
            }
            const int left = row.left() + tile + 14, width = right - left, half = row.height() / 2;
            painter->setPen(ink);
            painter->drawText(QRect(left, row.top(), width, half + 2), Qt::AlignLeft | Qt::AlignBottom,
                              QFontMetrics(font).elidedText(text, Qt::ElideRight, width));
            small.setBold(false); painter->setFont(small); painter->setPen(muted);
            painter->drawText(QRect(left, row.top() + half + 2, width, half - 2), Qt::AlignLeft | Qt::AlignTop,
                              QFontMetrics(small).elidedText(index.data(DetailRole).toString(), Qt::ElideMiddle, width));
        } else {
            font.setBold(kind != Nothing);
            painter->setFont(font); painter->setPen(kind == Nothing ? muted : ink);
            painter->drawText(row.adjusted(8, 0, -28, 0), Qt::AlignVCenter | (kind == Nothing ? Qt::AlignHCenter : Qt::AlignLeft),
                              QFontMetrics(font).elidedText(text, Qt::ElideRight, row.width() - 36));
            if (index.data(CurrentRole).toBool())
                painter->drawText(row.adjusted(0, 0, -12, 0), Qt::AlignVCenter | Qt::AlignRight, QStringLiteral("✓"));
        }
        painter->restore();
    }
};
}

TodoSwitcher::TodoSwitcher(QWidget *parent) : QFrame(parent, Qt::Popup | Qt::FramelessWindowHint) {
    setObjectName("todoSwitcher");
    setStyleSheet("#todoSwitcher{background:#fff7e3; border:1px solid #453324; border-radius:10px;}"
                  "QLineEdit{color:#453324; background:#fffdf6; border:1px solid #d8c4a0; border-radius:8px; padding:5px;}"
                  "QListWidget{background:transparent; border:0; outline:0;} QLabel{color:#7a6450; font-size:11px;}");
    auto *layout = new QVBoxLayout(this); layout->setContentsMargins(8, 8, 8, 6); layout->setSpacing(4);
    search_ = new QLineEdit(this); search_->setObjectName("todoSearch"); search_->setClearButtonEnabled(true);
    rows_ = new QListWidget(this); rows_->setObjectName("todoSwitchRows");
    rows_->setItemDelegate(new SwitcherDelegate(rows_));
    rows_->setFocusPolicy(Qt::NoFocus);
    rows_->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    rows_->setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
    hint_ = new QLabel(this); hint_->setAlignment(Qt::AlignCenter);
    layout->addWidget(search_); layout->addWidget(rows_, 1); layout->addWidget(hint_);
    search_->installEventFilter(this);
    connect(search_, &QLineEdit::textChanged, this, &TodoSwitcher::filter);
    connect(search_, &QLineEdit::returnPressed, this, &TodoSwitcher::activate);
    connect(rows_, &QListWidget::itemClicked, this, [this](QListWidgetItem *item) { rows_->setCurrentItem(item); activate(); });
}
void TodoSwitcher::open(Mode mode, const QVector<Entry> &lists, const QString &latest, const QStringList &recent, const QString &current) {
    mode_ = mode; lists_ = lists; latest_ = latest; recent_ = recent; current_ = current;
    search_->setPlaceholderText(tr("Find a list or folder…"));
    search_->setAccessibleName(tr("Find a list or folder…"));
    rows_->setAccessibleName(tr("Lists"));
    hint_->setText(tr("↑↓ choose · Enter open · Esc close"));
    search_->clear();
    filter();
    // As tall as what is in it, up to a limit; searching does not make it jump.
    int height = 0;
    for (int i = 0; i < rows_->count(); ++i) height += rows_->sizeHintForRow(i);
    setFixedHeight(qMin(maxHeight, height + search_->sizeHint().height() + hint_->sizeHint().height() + 28));
    show();
    search_->setFocus();
}
void TodoSwitcher::filter() {
    rows_->clear();
    const auto add = [this](Kind kind, const QString &text, const QString &slug = {}) {
        auto *item = new QListWidgetItem(text, rows_);
        item->setData(KindRole, kind); item->setData(SlugRole, slug);
        item->setFlags(kind == Section || kind == Nothing ? Qt::NoItemFlags : Qt::ItemIsEnabled | Qt::ItemIsSelectable);
        return item;
    };
    const auto addList = [&](const Entry &entry) {
        auto *item = add(List, entry.name, entry.slug);
        item->setData(DetailRole, entry.detail); item->setData(OpenRole, entry.open);
        item->setData(OverdueRole, entry.overdue); item->setData(CurrentRole, entry.slug == current_);
        item->setData(Qt::AccessibleTextRole, tr("%1, open tasks: %2").arg(entry.name).arg(entry.open));
        item->setToolTip(entry.name);
    };
    const auto wanted = todo::foldForSearch(search_->text().trimmed());
    if (wanted.isEmpty()) {
        if (mode_ == Mode::Open) add(Overview, tr("Overview"))->setData(CurrentRole, current_.isEmpty());
        QStringList shown;
        const auto section = [&](const QString &title, const QStringList &slugs) {
            bool headed = false;
            for (const auto &slug : slugs) {
                // The list on screen is where the user already is: it stays in "All".
                if (shown.contains(slug) || slug == current_) continue;
                for (const auto &entry : std::as_const(lists_)) {
                    if (entry.slug != slug) continue;
                    if (!headed) { add(Section, title); headed = true; }
                    addList(entry); shown << slug;
                }
            }
        };
        section(tr("Latest session"), {latest_});
        section(tr("Recent"), recent_);
        bool headed = false;
        for (const auto &entry : std::as_const(lists_)) {
            if (shown.contains(entry.slug)) continue;
            if (!headed) { add(Section, tr("All")); headed = true; }
            addList(entry);
        }
        if (mode_ == Mode::Open) add(NewList, tr("+ New list…"));
    } else {
        QVector<std::pair<int, int>> found; // Rank, then place in the lists.
        for (int i = 0; i < lists_.size(); ++i)
            if (const int how = rank(lists_[i], wanted); how >= 0) found.append({how, i});
        std::sort(found.begin(), found.end());
        for (const auto &[how, i] : std::as_const(found)) addList(lists_[i]);
        if (found.isEmpty()) {
            add(Nothing, tr("Nothing found"));
            if (mode_ == Mode::Open) add(NewList, tr("+ Create list “%1”").arg(search_->text().simplified()));
        }
    }
    for (int i = 0; i < rows_->count(); ++i)
        if (rows_->item(i)->flags() & Qt::ItemIsSelectable) { rows_->setCurrentRow(i); break; }
}
void TodoSwitcher::activate() {
    const auto *item = rows_->currentItem();
    if (!item || !(item->flags() & Qt::ItemIsSelectable)) return;
    const int kind = item->data(KindRole).toInt();
    const auto slug = item->data(SlugRole).toString();
    const auto typed = search_->text().simplified();
    hide(); // Before the panel moves on, which may ask for focus.
    if (kind == NewList) emit createRequested(typed);
    else emit picked(slug);
}
void TodoSwitcher::step(int by) {
    for (int row = rows_->currentRow() + by; row >= 0 && row < rows_->count(); row += by) {
        if (!(rows_->item(row)->flags() & Qt::ItemIsSelectable)) continue;
        rows_->setCurrentRow(row);
        return;
    }
}
bool TodoSwitcher::eventFilter(QObject *watched, QEvent *event) {
    if (watched == search_ && event->type() == QEvent::KeyPress) {
        const auto key = static_cast<QKeyEvent *>(event)->key();
        if (key == Qt::Key_Down) { step(1); return true; }
        if (key == Qt::Key_Up) { step(-1); return true; }
        if (key == Qt::Key_Escape) { hide(); return true; } // Only the popup, not the panel.
    }
    return QFrame::eventFilter(watched, event);
}
}
