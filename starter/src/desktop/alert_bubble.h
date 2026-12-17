#pragma once
#include "sessions/alerts.h"
#include <QLabel>
#include <QPushButton>
#include <QTimer>
#include <QWidget>
#include <functional>

namespace pet {
// One compact, single-line toast beside the pet: "● Needs approval  abc-web  +2  Open  ×".
// Provider, session ID and path live in the tooltip. Clicking it opens the agent's
// own terminal or editor; replies happen there.
class AlertBubble : public QWidget {
    Q_OBJECT
public:
    explicit AlertBubble(QWidget *parent = nullptr);
    void present(const AlertText &text, const QString &kind, int more);
    void place(const QRect &pet, const QVector<QRect> &screens);
    // Right of the pet, else left, else above, else below: the first side that fits the screen and
    // clears every `avoid` rect (other bubbles), else the first that fits; always clamped to the screen.
    static QPoint placement(const QRect &pet, QSize bubble, const QRect &screen, const QVector<QRect> &avoid = {});
    QString title() const { return title_->text(); }
    QString label() const { return label_; }
    QString footer() const { return more_->isVisible() ? more_->text() : QString(); }
signals:
    void focusRequested();
    void listRequested();
    void dismissRequested();
protected:
    void changeEvent(QEvent *) override;
    void paintEvent(QPaintEvent *) override;
    void mouseReleaseEvent(QMouseEvent *) override;
private:
    void retranslate(); // Labels set once; the alert itself is presented again on the next refresh.
    QLabel *title_, *name_;
    QPushButton *more_, *open_, *dismiss_;
    QString label_;
    QColor accent_;
};

// A short speech bubble for the pet's own remarks (bedtime, Monday blues): the alert bubble's look
// without buttons. It dismisses itself after `ms`, or when clicked. A remark with `details`, such as the
// daily recap, shows them on the first click instead and stays up a little longer. A remark of several lines
// shows its first as the headline and the rest below it, lighter. `card` is the details as Qt rich text, for ones
// with a layout of their own (the recap's counts in a column); `details` stays what `text()` and the tray say.
// `ask` is a remark that wants an answer (a reminder): it adds Done, Later and Skip today. A click on the
// words (after any details) counts as Done, so `clicked` is the answer "done" however it was given.
class NoteBubble : public QWidget {
    Q_OBJECT
public:
    static constexpr int defaultMs = 7000;
    explicit NoteBubble(QWidget *parent = nullptr);
    void say(const QString &text, const QRect &pet, const QVector<QRect> &screens, const QString &details = {},
             int ms = defaultMs, const QString &card = {});
    // `action` relabels Done. With `actionTip` the action is the button's own (`acted`, then `clicked`), and a click on
    // the words is a plain Done; without one, both start the action.
    void ask(const QString &text, const QRect &pet, const QVector<QRect> &screens, const QString &details = {},
             int ms = defaultMs, const QString &action = {}, const QString &actionTip = {},
             const QString &card = {});
    // A task that is due: Done, or Snooze, which offers how long. A click on the words is neither (`clicked`
    // without `acted`).
    void askDue(const QString &text, const QRect &pet, const QVector<QRect> &screens, int ms);
    QString text() const { return text_; } // As plain words, whatever the label draws.
    bool asking() const { return !buttons_->isHidden(); }
    bool hasDetails() const { return !details_.isEmpty(); }
    // Follows the pet: places it again where it is now, clear of what `avoid` names.
    void place(const QRect &pet, const QVector<QRect> &screens);
    void setAvoid(std::function<QVector<QRect>()> avoid) { avoid_ = std::move(avoid); }
signals:
    void clicked(); // A click that hides it, before it hides; for a question, the answer "done".
    void acted(); // The Done button was pressed, just before `clicked`: the question's action, rather than a click on its words.
    void later(); // The question was put off; it hid.
    void skipped(); // The question was dropped for today; it hid.
    void snoozed(int minutes); // A due task was put off; 0 is until this time tomorrow. It hid.
    void outdated(); // The language changed while it showed; it hid, since its words were in the old one.
protected:
    void changeEvent(QEvent *) override;
    void paintEvent(QPaintEvent *) override;
    void mouseReleaseEvent(QMouseEvent *) override;
private:
    void present(const QString &text, int ms, const QString &card = {});
    // Which buttons show: a question's, a due task's, or its snooze choices.
    enum class Answers { Question, Due, Snooze };
    void offer(Answers answers);
    void retranslate();
    QLabel *label_;
    QWidget *buttons_;
    QPushButton *done_, *later_, *skip_, *snooze_, *quarter_, *hour_, *tomorrow_;
    QTimer hide_;
    QString details_, card_, text_;
    QRect pet_;
    QVector<QRect> screens_;
    std::function<QVector<QRect>()> avoid_;
};
}
