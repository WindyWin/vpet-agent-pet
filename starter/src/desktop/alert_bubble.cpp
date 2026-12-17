#include "alert_bubble.h"
#include "desktop/overlay.h"
#include <utility>
#include <QEvent>
#include <QHBoxLayout>
#include <QMouseEvent>
#include <QPainter>
#include <QVBoxLayout>

namespace pet {
AlertBubble::AlertBubble(QWidget *parent) : QWidget(parent) {
    // Unmanaged like a tooltip, so window managers neither re-place it nor list it.
    setWindowFlags(Qt::Tool | Qt::FramelessWindowHint | Qt::WindowStaysOnTopHint | Qt::WindowDoesNotAcceptFocus |
                   Qt::X11BypassWindowManagerHint);
    setAttribute(Qt::WA_TranslucentBackground);
    setAttribute(Qt::WA_ShowWithoutActivating);
    setAttribute(Qt::WA_MacAlwaysShowToolWindow);
    overlay::prepare(this, true, false);
    setCursor(Qt::PointingHandCursor);
    auto *layout = new QHBoxLayout(this);
    layout->setContentsMargins(26, 6, 8, 6); layout->setSpacing(8);
    title_ = new QLabel(this); title_->setStyleSheet("color:#453324; font-weight:600;");
    name_ = new QLabel(this); name_->setStyleSheet("color:#6b5643;");
    title_->setTextFormat(Qt::PlainText); name_->setTextFormat(Qt::PlainText);
    layout->addWidget(title_); layout->addWidget(name_);
    more_ = new QPushButton(this); open_ = new QPushButton(this); dismiss_ = new QPushButton("×", this);
    more_->setStyleSheet("QPushButton{color:#8a4b12; background:#f3e3c3; border:0; border-radius:8px; padding:1px 7px; font-weight:600;}"
                         "QPushButton:hover{background:#ecd3a5;}");
    for (auto *button : {open_, dismiss_})
        button->setStyleSheet("QPushButton{color:#8a4b12; font-weight:600; border:0; padding:0 3px;}"
                              "QPushButton:hover{text-decoration:underline;}");
    dismiss_->setStyleSheet(dismiss_->styleSheet() + "QPushButton{font-size:15px;}");
    for (auto *button : {more_, open_, dismiss_}) { button->setFlat(true); button->setCursor(Qt::PointingHandCursor); }
    retranslate();
    layout->addWidget(more_); layout->addWidget(open_); layout->addWidget(dismiss_);
    connect(more_, &QPushButton::clicked, this, &AlertBubble::listRequested);
    connect(open_, &QPushButton::clicked, this, &AlertBubble::focusRequested);
    connect(dismiss_, &QPushButton::clicked, this, &AlertBubble::dismissRequested);
}
void AlertBubble::retranslate() {
    setAccessibleName(tr("Agent Pet alert"));
    open_->setText(tr("Open"));
    more_->setAccessibleName(tr("Show running sessions")); more_->setToolTip(tr("Show running sessions"));
    open_->setAccessibleName(tr("Open the agent's terminal or editor")); open_->setToolTip(tr("Bring the agent's terminal or editor forward"));
    dismiss_->setAccessibleName(tr("Dismiss alert")); dismiss_->setToolTip(tr("Dismiss"));
}
void AlertBubble::changeEvent(QEvent *event) {
    if (event->type() == QEvent::LanguageChange) { retranslate(); adjustSize(); }
    QWidget::changeEvent(event);
}
void AlertBubble::present(const AlertText &text, const QString &kind, int more) {
    title_->setText(text.title);
    name_->setText(fontMetrics().elidedText(text.name, Qt::ElideMiddle, 180));
    label_ = text.label;
    setToolTip(text.label + "\n" + text.tooltip);
    more_->setText(QString("+%1").arg(more)); more_->setVisible(more > 0);
    accent_ = kind == "attention" ? QColor("#d9480f") : kind == "exhausted" ? QColor("#e67700")
            : kind == "error" ? QColor("#c92a2a") : QColor("#2b8a3e");
    setAccessibleDescription(text.title + ": " + text.label);
    adjustSize();
    update();
}
QPoint AlertBubble::placement(const QRect &pet, QSize bubble, const QRect &screen, const QVector<QRect> &avoid) {
    constexpr int gap = 8;
    const int top = pet.top() + pet.height() / 5, middle = pet.center().x() - bubble.width() / 2;
    // The ones above and below never cover the pet, so when the pet sits near a screen edge
    // they slide along that edge instead of being rejected for overhanging it.
    const int bent = qBound(screen.left(), middle, qMax(screen.left(), screen.right() - bubble.width() + 1));
    // Likewise the ones beside the pet slide up when they would run off the bottom of the screen.
    const int side = qBound(screen.top(), top, qMax(screen.top(), screen.bottom() - bubble.height() + 1));
    const QPoint candidates[] = {{pet.right() + 1 + gap, side}, {pet.left() - gap - bubble.width(), side},
                                 {bent, pet.top() - gap - bubble.height()}, {bent, pet.bottom() + 1 + gap}};
    const auto clear = [&](const QRect &area) {
        for (const auto &other : avoid) if (area.intersects(other)) return false;
        return true;
    };
    QPoint position = candidates[0];
    bool found = false;
    for (const auto &candidate : candidates)
        if (screen.contains(QRect(candidate, bubble)) && clear(QRect(candidate, bubble))) { position = candidate; found = true; break; }
    if (!found)
        for (const auto &candidate : candidates)
            if (screen.contains(QRect(candidate, bubble))) { position = candidate; found = true; break; }
    if (!found) {
        // Nowhere whole on the screen: hug its edge, but the clamp must not drop the popup
        // across the pet, which would hide it; end it above the pet, or start below it.
        position = {qBound(screen.left(), position.x(), qMax(screen.left(), screen.right() - bubble.width() + 1)),
                    qBound(screen.top(), position.y(), qMax(screen.top(), screen.bottom() - bubble.height() + 1))};
        if (QRect(position, bubble).intersects(pet))
            position.ry() = pet.top() - gap - bubble.height() >= screen.top() ? pet.top() - gap - bubble.height()
                : qMin(pet.bottom() + 1 + gap, qMax(screen.top(), screen.bottom() - bubble.height() + 1));
    }
    return position;
}
void AlertBubble::place(const QRect &pet, const QVector<QRect> &screens) {
    QRect screen = screens.value(0, pet);
    for (const auto &area : screens) if (area.contains(pet.center())) { screen = area; break; }
    overlay::place(this, placement(pet, size(), screen));
}
void AlertBubble::mouseReleaseEvent(QMouseEvent *event) {
    if (event->button() == Qt::LeftButton && rect().contains(event->position().toPoint())) emit focusRequested();
}
void AlertBubble::paintEvent(QPaintEvent *) {
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing);
    const QRectF body = QRectF(rect()).adjusted(1, 1, -1, -1);
    painter.setPen(QPen(QColor("#453324"), 1.2)); painter.setBrush(QColor("#fff7e3"));
    painter.drawRoundedRect(body, body.height() / 2, body.height() / 2);
    painter.setPen(Qt::NoPen); painter.setBrush(accent_);
    painter.drawEllipse(QPointF(14, body.center().y()), 5, 5);
}
NoteBubble::NoteBubble(QWidget *parent) : QWidget(parent) {
    setWindowFlags(Qt::Tool | Qt::FramelessWindowHint | Qt::WindowStaysOnTopHint | Qt::WindowDoesNotAcceptFocus |
                   Qt::X11BypassWindowManagerHint);
    setAttribute(Qt::WA_TranslucentBackground);
    setAttribute(Qt::WA_ShowWithoutActivating);
    setAttribute(Qt::WA_MacAlwaysShowToolWindow);
    overlay::prepare(this, true, false);
    setAccessibleName(tr("Agent Pet note"));
    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(16, 8, 16, 8); layout->setSpacing(4);
    label_ = new QLabel(this);
    label_->setTextFormat(Qt::PlainText); label_->setWordWrap(true);
    label_->setStyleSheet("color:#453324; font-weight:600;");
    label_->setMaximumWidth(260);
    layout->addWidget(label_);
    // The answers to a question, hidden for a plain remark.
    buttons_ = new QWidget(this);
    auto *row = new QHBoxLayout(buttons_);
    row->setContentsMargins(0, 0, 0, 0); row->setSpacing(6);
    done_ = new QPushButton(buttons_); later_ = new QPushButton(buttons_); skip_ = new QPushButton(buttons_);
    snooze_ = new QPushButton(buttons_); quarter_ = new QPushButton(buttons_); hour_ = new QPushButton(buttons_);
    tomorrow_ = new QPushButton(buttons_);
    snooze_->setObjectName("noteSnooze"); quarter_->setObjectName("noteSnooze15"); hour_->setObjectName("noteSnooze60");
    tomorrow_->setObjectName("noteSnoozeTomorrow");
    done_->setStyleSheet("QPushButton{color:#fff7e3; background:#8a4b12; border:0; border-radius:8px; padding:2px 10px; font-weight:600;}"
                         "QPushButton:hover{background:#6f3b0d;}");
    for (auto *button : {later_, skip_, snooze_, quarter_, hour_, tomorrow_})
        button->setStyleSheet("QPushButton{color:#8a4b12; background:#f3e3c3; border:0; border-radius:8px; padding:2px 10px; font-weight:600;}"
                              "QPushButton:hover{background:#ecd3a5;}");
    for (auto *button : {done_, later_, skip_, snooze_, quarter_, hour_, tomorrow_}) {
        button->setFlat(true); button->setCursor(Qt::PointingHandCursor); row->addWidget(button);
    }
    row->addStretch();
    layout->addWidget(buttons_);
    buttons_->hide();
    retranslate();
    hide_.setSingleShot(true);
    connect(&hide_, &QTimer::timeout, this, &QWidget::hide);
    connect(done_, &QPushButton::clicked, this, [this] { hide(); emit acted(); emit clicked(); });
    connect(later_, &QPushButton::clicked, this, [this] { hide(); emit later(); });
    connect(skip_, &QPushButton::clicked, this, [this] { hide(); emit skipped(); });
    connect(snooze_, &QPushButton::clicked, this, [this] {
        offer(Answers::Snooze);
        adjustSize(); place(pet_, screens_); hide_.start();
    });
    for (const auto &[button, minutes] : {std::pair{quarter_, 15}, std::pair{hour_, 60}, std::pair{tomorrow_, 0}})
        connect(button, &QPushButton::clicked, this, [this, minutes = minutes] { hide(); emit snoozed(minutes); });
}
void NoteBubble::retranslate() {
    setAccessibleName(tr("Agent Pet note"));
    done_->setText(tr("Done")); later_->setText(tr("Later")); skip_->setText(tr("Skip today"));
    snooze_->setText(tr("Snooze")); quarter_->setText(tr("15 min")); hour_->setText(tr("1 hour")); tomorrow_->setText(tr("Tomorrow"));
    tomorrow_->setToolTip(tr("Remind me at this task's time tomorrow"));
    later_->setToolTip(tr("Remind me again in 10 minutes")); skip_->setToolTip(tr("Don't remind me again until tomorrow"));
}
void NoteBubble::say(const QString &text, const QRect &pet, const QVector<QRect> &screens, const QString &details, int ms,
                     const QString &card) {
    details_ = details; card_ = card; pet_ = pet; screens_ = screens;
    buttons_->hide();
    setCursor(details.isEmpty() ? Qt::ArrowCursor : Qt::PointingHandCursor);
    setToolTip(details.isEmpty() ? QString() : tr("Click for more"));
    present(text, ms);
}
void NoteBubble::ask(const QString &text, const QRect &pet, const QVector<QRect> &screens, const QString &details, int ms,
                     const QString &action, const QString &actionTip, const QString &card) {
    details_ = details; card_ = card; pet_ = pet; screens_ = screens;
    offer(Answers::Question);
    done_->setText(action.isEmpty() ? tr("Done") : action);
    done_->setToolTip(actionTip);
    setCursor(Qt::PointingHandCursor);
    const bool wordsAct = !action.isEmpty() && actionTip.isEmpty();
    setToolTip(details.isEmpty() ? (wordsAct ? tr("Click to start the break") : tr("Click to say it's done")) : tr("Click for more"));
    present(text, ms);
}
void NoteBubble::askDue(const QString &text, const QRect &pet, const QVector<QRect> &screens, int ms) {
    details_.clear(); card_.clear(); pet_ = pet; screens_ = screens;
    offer(Answers::Due);
    done_->setText(tr("Done")); done_->setToolTip({});
    setCursor(Qt::PointingHandCursor);
    setToolTip(tr("Click to open the list"));
    present(text, ms);
}
void NoteBubble::offer(Answers answers) {
    done_->setVisible(answers != Answers::Snooze);
    later_->setVisible(answers == Answers::Question); skip_->setVisible(answers == Answers::Question);
    snooze_->setVisible(answers == Answers::Due);
    for (auto *button : {quarter_, hour_, tomorrow_}) button->setVisible(answers == Answers::Snooze);
    buttons_->show();
}
void NoteBubble::changeEvent(QEvent *event) {
    if (event->type() == QEvent::LanguageChange) {
        retranslate(); adjustSize();
        // What it says was worded in the old language and cannot be translated here: it goes, and whoever said it
        // may say it again.
        if (isVisible()) { hide_.stop(); details_.clear(); card_.clear(); hide(); emit outdated(); }
    }
    QWidget::changeEvent(event);
}
void NoteBubble::place(const QRect &pet, const QVector<QRect> &screens) {
    pet_ = pet; screens_ = screens;
    QRect screen = screens_.value(0, pet_);
    for (const auto &area : screens_) if (area.contains(pet_.center())) { screen = area; break; }
    overlay::place(this, AlertBubble::placement(pet_, size(), screen, avoid_ ? avoid_() : QVector<QRect>()));
}
// A summary's parts, such as "longest run 22 min", each stay on one line: it wraps at the dots between them.
static QString wholeParts(const QString &line) {
    const QString dot = QString(" ") + QChar(0x00b7) + " ";
    auto parts = line.split(dot);
    if (parts.size() < 2) return line;
    for (auto &part : parts) if (part.size() <= 30) part.replace(' ', QChar(0x00a0));
    return parts.join(dot);
}
// A remark of several lines reads as a headline and its small print; one with a card draws that as it is.
void NoteBubble::present(const QString &text, int ms, const QString &card) {
    constexpr int shownLines = 8;
    text_ = text;
    label_->setMinimumWidth(card.isEmpty() ? 0 : 220);
    if (!card.isEmpty()) {
        label_->setTextFormat(Qt::RichText);
        label_->setStyleSheet("color:#453324;");
        label_->setText(card);
    } else if (text.contains('\n')) {
        auto lines = text.split('\n');
        if (lines.size() > shownLines) { lines = lines.mid(0, shownLines); lines.last() += QChar(0x2026); }
        QString html = "<div><b>" + lines.first().toHtmlEscaped() + "</b></div>";
        for (const auto &line : lines.mid(1)) html += "<div style='color:#6b5643'>" + wholeParts(line).toHtmlEscaped() + "</div>";
        label_->setTextFormat(Qt::RichText);
        label_->setStyleSheet("color:#453324;");
        label_->setText(html);
    } else {
        label_->setTextFormat(Qt::PlainText);
        label_->setStyleSheet("color:#453324; font-weight:600;");
        label_->setText(wholeParts(text));
    }
    setAccessibleDescription(text);
    adjustSize();
    place(pet_, screens_);
    show(); raise(); hide_.start(ms);
}
void NoteBubble::mouseReleaseEvent(QMouseEvent *) {
    if (details_.isEmpty()) { hide(); emit clicked(); return; }
    const auto details = details_, card = card_;
    details_.clear(); card_.clear();
    setCursor(Qt::ArrowCursor); setToolTip({});
    present(details, qMax(15000, hide_.interval()), card);
}
void NoteBubble::paintEvent(QPaintEvent *) {
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing);
    const QRectF body = QRectF(rect()).adjusted(1, 1, -1, -1);
    painter.setPen(QPen(QColor("#453324"), 1.2)); painter.setBrush(QColor("#fff7e3"));
    painter.drawRoundedRect(body, 14, 14);
}
}
