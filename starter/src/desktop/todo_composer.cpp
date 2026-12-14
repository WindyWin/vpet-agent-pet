#include "todo_composer.h"
#include "desktop/todo_note.h"
#include "i18n/contexts.h"
#include "i18n/language.h"
#include "todo/document.h"
#include <QCalendarWidget>
#include <QDragEnterEvent>
#include <QHBoxLayout>
#include <QKeyEvent>
#include <QLineEdit>
#include <QLocale>
#include <QMenu>
#include <QPushButton>
#include <QRegularExpression>
#include <QScrollArea>
#include <QToolButton>
#include <QVBoxLayout>
#include <QWidgetAction>

namespace pet {
static constexpr int thumb = 36, minLines = 2, maxLines = 5;

static QLocale interfaceLocale() {
    return QLocale(i18n::installed() == i18n::Language::Vietnamese ? QLocale::Vietnamese : QLocale::English);
}
QString dueLabel(const todo::Due &due, QDate today) {
    if (!due.isValid()) return {};
    const auto locale = interfaceLocale();
    const auto days = today.daysTo(due.date);
    const QString day = days == 0 ? ::Todo::tr("Today")
        : days == -1 ? ::Todo::tr("Yesterday")
        : days == 1 ? ::Todo::tr("Tomorrow")
        : days > 1 && days < 7 ? locale.dayName(due.date.dayOfWeek(), QLocale::ShortFormat)
        : locale.toString(due.date, due.date.year() == today.year() ? QStringLiteral("d MMM") : QStringLiteral("d MMM yyyy"));
    return due.time.isValid() ? day + ' ' + due.time.toString("HH:mm") : day;
}

TodoComposer::TodoComposer(QWidget *parent) : QWidget(parent) {
    now = [] { return QDateTime::currentDateTime(); };
    setAcceptDrops(true);
    auto *layout = new QVBoxLayout(this); layout->setContentsMargins(0, 0, 0, 0); layout->setSpacing(4);
    target_ = new QToolButton(this); target_->setObjectName("todoTarget"); target_->hide();
    layout->addWidget(target_, 0, Qt::AlignLeft);
    connect(target_, &QToolButton::clicked, this, &TodoComposer::targetRequested);
    input_ = new NoteEdit(this); input_->setObjectName("todoAdd");
    input_->setTabChangesFocus(true);
    input_->installEventFilter(this);
    input_->picture = [this](const QVector<QImage> &images) { addPictures(images); };
    layout->addWidget(input_);

    strip_ = new QScrollArea(this); strip_->setObjectName("todoAddPictures");
    strip_->setFrameShape(QFrame::NoFrame); strip_->setWidgetResizable(true);
    strip_->setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    strip_->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    strip_->setStyleSheet("QScrollArea, QScrollArea > QWidget > QWidget{background:transparent;}");
    auto *row = new QWidget;
    stripLayout_ = new QHBoxLayout(row); stripLayout_->setContentsMargins(0, 0, 0, 0); stripLayout_->addStretch(1);
    strip_->setWidget(row);
    strip_->setFixedHeight(thumb + 10);
    strip_->hide();
    layout->addWidget(strip_);

    auto *bottom = new QHBoxLayout; bottom->setSpacing(6);
    day_ = new QToolButton(this); day_->setObjectName("todoDate");
    day_->setPopupMode(QToolButton::InstantPopup);
    days_ = new QMenu(this);
    today_ = days_->addAction(QString()); tomorrow_ = days_->addAction(QString()); nextWeek_ = days_->addAction(QString());
    other_ = days_->addMenu(QString());
    calendar_ = new QCalendarWidget; calendar_->setGridVisible(false);
    calendar_->setVerticalHeaderFormat(QCalendarWidget::NoVerticalHeader);
    auto *holder = new QWidgetAction(other_);
    holder->setDefaultWidget(calendar_);
    other_->addAction(holder);
    days_->addSeparator();
    noDate_ = days_->addAction(QString());
    day_->setMenu(days_);
    time_ = new QLineEdit(this); time_->setObjectName("todoTime"); time_->setMaxLength(8); time_->setFixedWidth(72);
    add_ = new QPushButton(QStringLiteral("+"), this); add_->setObjectName("todoAddButton"); add_->setFixedWidth(44);
    // The main action of the panel: filled, unlike the other buttons.
    add_->setStyleSheet("QPushButton{color:#fffdf6; background:#8a4b12; font-size:18px; padding:0;}"
                        "QPushButton:hover, QPushButton:focus{background:#a85d1c;}");
    for (QWidget *control : {static_cast<QWidget *>(day_), static_cast<QWidget *>(time_), static_cast<QWidget *>(add_)})
        control->setFixedHeight(32);
    bottom->addWidget(day_); bottom->addWidget(time_); bottom->addStretch(1); bottom->addWidget(add_);
    layout->addLayout(bottom);

    connect(today_, &QAction::triggered, this, [this] { setDate(now().date()); });
    connect(tomorrow_, &QAction::triggered, this, [this] { setDate(now().date().addDays(1)); });
    connect(nextWeek_, &QAction::triggered, this, [this] { setDate(now().date().addDays(7)); });
    connect(noDate_, &QAction::triggered, this, [this] { time_->clear(); setDate({}); });
    connect(days_, &QMenu::aboutToShow, this, [this] { calendar_->setSelectedDate(date_.isValid() ? date_ : now().date()); });
    connect(calendar_, &QCalendarWidget::clicked, this, [this](QDate date) { setDate(date); days_->close(); });
    connect(add_, &QPushButton::clicked, this, &TodoComposer::submitted);
    connect(time_, &QLineEdit::returnPressed, this, &TodoComposer::submitted);
    connect(time_, &QLineEdit::textChanged, this, [this] {
        time_->setStyleSheet(timeUnreadable() ? "QLineEdit{border-color:#b3261e;}" : "");
    });
    connect(input_, &QPlainTextEdit::textChanged, this, &TodoComposer::grow);
    retranslate();
    grow();
}
NoteEdit *TodoComposer::input() const { return input_; }
void TodoComposer::retranslate() {
    const auto keys = QKeySequence(Qt::CTRL | Qt::Key_Return).toString(QKeySequence::NativeText);
    input_->setPlaceholderText(tr("New task… (@2d, !)\nMore lines and pictures become its note"));
    input_->setAccessibleName(tr("New task"));
    add_->setToolTip(tr("Add task (%1)").arg(keys));
    add_->setAccessibleName(tr("Add task (%1)").arg(keys));
    today_->setText(::Todo::tr("Today"));
    tomorrow_->setText(::Todo::tr("Tomorrow"));
    nextWeek_->setText(tr("In a week"));
    other_->setTitle(tr("Other day"));
    noDate_->setText(tr("No date"));
    calendar_->setLocale(interfaceLocale());
    setTarget(targetName_);
    time_->setPlaceholderText(tr("Time"));
    time_->setToolTip(tr("Optional, such as 15:00 or 9am. A task with a time reminds you."));
    time_->setAccessibleName(tr("Time"));
    refresh();
}
void TodoComposer::refresh() {
    const auto words = date_.isValid() ? dueLabel({date_, {}}, now().date()) : tr("Date");
    day_->setText(words + QStringLiteral("  ▾"));
    day_->setAccessibleName(date_.isValid() ? tr("Date: %1").arg(words) : tr("Date"));
    day_->setStyleSheet(QStringLiteral("QToolButton{color:#453324; background:%1; border:1px solid #d8c4a0; border-radius:8px;"
                                       " padding:4px 8px;} QToolButton::menu-indicator{image:none;}")
                            .arg(date_.isValid() ? "#ffe0bd" : "#fffdf6"));
    noDate_->setEnabled(date_.isValid() || !time_->text().isEmpty());
}
void TodoComposer::setDate(QDate date) {
    date_ = date;
    refresh();
}
void TodoComposer::focus() { input_->setFocus(); }
void TodoComposer::setTarget(const QString &list) {
    targetName_ = list;
    const auto words = list.isEmpty() ? QString() : tr("Into: %1").arg(list);
    target_->setText(target_->fontMetrics().elidedText(words, Qt::ElideRight, 280) + QStringLiteral("  ▾"));
    target_->setAccessibleName(words);
    target_->setToolTip(tr("Choose where the task goes"));
    target_->setVisible(!list.isEmpty());
}
QString TodoComposer::title() const {
    for (const auto &line : input_->toPlainText().split('\n'))
        if (!line.trimmed().isEmpty()) return line.trimmed();
    return {};
}
QString TodoComposer::note() const {
    auto lines = input_->toPlainText().split('\n');
    while (!lines.isEmpty() && lines.first().trimmed().isEmpty()) lines.removeFirst();
    if (!lines.isEmpty()) lines.removeFirst();
    return todo::Document::tidyNote(lines.join('\n'));
}
bool TodoComposer::isEmpty() const { return title().isEmpty() && pictures_.isEmpty(); }
// 15, 15:00, 15h30, 9am, 9:30 pm.
QTime TodoComposer::time() const {
    static const QRegularExpression clock("^(\\d{1,2})(?:[:.h](\\d{2})?)?\\s*(am|pm)?$", QRegularExpression::CaseInsensitiveOption);
    const auto m = clock.match(time_->text().trimmed());
    if (!m.hasMatch()) return {};
    int hour = m.captured(1).toInt();
    const auto half = m.captured(3).toLower();
    if (!half.isEmpty()) {
        if (hour < 1 || hour > 12) return {};
        hour = hour % 12 + (half == "pm" ? 12 : 0);
    }
    return QTime(hour, m.captured(2).toInt()); // Invalid past 23:59.
}
bool TodoComposer::timeUnreadable() const { return !time_->text().trimmed().isEmpty() && !time().isValid(); }
QString TodoComposer::taskText() const {
    const auto stamp = now();
    const auto written = todo::expandShorthands(title(), stamp);
    const auto at = time();
    if (!date_.isValid() && !at.isValid()) return written;
    const auto parts = todo::tokens(written);
    todo::Due due{date_.isValid() ? date_ : parts.due.date, at.isValid() ? at : parts.due.time};
    // A time alone means its next coming.
    if (!due.date.isValid()) due.date = at > stamp.time() ? stamp.date() : stamp.date().addDays(1);
    return parts.title + (parts.important ? " !" : "") + ' ' + due.token();
}
void TodoComposer::addPictures(const QVector<QImage> &images) {
    pictures_ += images;
    thumbnails();
}
void TodoComposer::clear() {
    input_->clear();
    time_->clear();
    pictures_.clear();
    thumbnails();
    setDate({});
}
void TodoComposer::thumbnails() {
    while (stripLayout_->count() > 1) {
        auto *item = stripLayout_->takeAt(0);
        if (auto *widget = item->widget()) { widget->hide(); widget->deleteLater(); }
        delete item;
    }
    for (int i = 0; i < pictures_.size(); ++i) {
        auto *button = new QToolButton; button->setObjectName("todoPending");
        button->setIcon(QIcon(QPixmap::fromImage(pictures_[i].scaled(thumb * 2, thumb * 2, Qt::KeepAspectRatio, Qt::SmoothTransformation))));
        button->setIconSize({thumb, thumb});
        button->setText(QStringLiteral("✕")); button->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
        button->setToolTip(tr("Remove picture")); button->setAccessibleName(tr("Remove picture %1").arg(i + 1));
        connect(button, &QToolButton::clicked, this, [this, i] {
            if (i < pictures_.size()) pictures_.removeAt(i);
            thumbnails();
        }, Qt::QueuedConnection);
        stripLayout_->insertWidget(stripLayout_->count() - 1, button);
    }
    strip_->setVisible(!pictures_.isEmpty());
}
void TodoComposer::grow() {
    const int lines = qBound(minLines, int(input_->document()->size().height()), maxLines);
    // Frame, padding and the document's own margin around the lines.
    input_->setFixedHeight(lines * input_->fontMetrics().lineSpacing() + 2 * int(input_->document()->documentMargin()) + 12);
}
bool TodoComposer::eventFilter(QObject *watched, QEvent *event) {
    if (watched == input_ && event->type() == QEvent::KeyPress) {
        const auto *key = static_cast<QKeyEvent *>(event);
        if ((key->key() == Qt::Key_Return || key->key() == Qt::Key_Enter) && key->modifiers() & Qt::ControlModifier) {
            emit submitted();
            return true;
        }
    }
    return QWidget::eventFilter(watched, event);
}
void TodoComposer::keyPressEvent(QKeyEvent *event) {
    if ((event->key() == Qt::Key_Return || event->key() == Qt::Key_Enter) && event->modifiers() & Qt::ControlModifier) {
        emit submitted();
        return;
    }
    QWidget::keyPressEvent(event);
}
void TodoComposer::dragEnterEvent(QDragEnterEvent *event) {
    if (hasPictures(event->mimeData())) event->acceptProposedAction();
}
void TodoComposer::dropEvent(QDropEvent *event) {
    const auto images = pet::pictures(event->mimeData());
    if (images.isEmpty()) return;
    event->acceptProposedAction();
    addPictures(images);
}
void TodoComposer::resizeEvent(QResizeEvent *event) {
    QWidget::resizeEvent(event);
    grow(); // Lines wrap to the width.
}
}
