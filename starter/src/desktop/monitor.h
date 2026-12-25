#pragma once
#include "alert_bubble.h"
#include "hosts/focus_service.h"
#include "ipc/local.h"
#include "pet_window.h"
#include "session_list.h"
#include "sessions/alerts.h"
#include "sessions/process_watch.h"
#include "sessions/recap.h"
#include "todo/schedule.h"
#include <QHash>
#include <QTimer>
#include <functional>
#include <memory>

namespace pet {
// Connects received events to session state, aggregate playback, the attention
// badge, the alert bubble and the running-sessions list. It lives as long as the
// pet, so closing settings or preview never interrupts monitoring; Quit stops it.
class Monitor : public QObject {
    Q_OBJECT
public:
    // Focus is optional: without it, sessions cannot be brought forward or checked for being in view.
    explicit Monitor(PetWindow &window, std::shared_ptr<hosts::FocusService> focus = nullptr);
    // Takes a receiver that already holds the single-instance lock.
    void listen(std::unique_ptr<Receiver> receiver);
    // True when the event changed anything: a session event that was accepted, or a custom event that made the pet react.
    bool apply(const Event &event, qint64 now);
    // Custom events, and agent events once they are applied, are answered by the player's rule table (the plugin packs'
    // events.json). They are reactions only: the runtime still keeps them away from a session that needs the user.
    Random random = systemRandom(); // Which rule answers when several match; tests script it.
    void update(qint64 now);
    void stop();
    void restoreSessions(const QString &path);
    bool checkpointSessions();
    bool active() const { return active_; }
    Sessions &sessions() { return sessions_; }
    AlertQueue &queue() { return queue_; }
    AlertBubble &bubble() { return bubble_; }
    NoteBubble &note() { return note_; }
    SessionList &sessionList() { return list_; }
    Recap &recap() { return recap_; }
    // Says today's recap in the speech bubble; a click on it shows the per-project breakdown.
    void showRecap();
    // The same for the last 7 days, this month or last month; a click shows its card.
    void showRecap(RecapSpan span);
    void startMovementBreak(); // Manual action or an accepted Break Buddy reminder.
    void dismiss();
    void toggleSessions();
    // Brings the session's terminal or editor forward; false when its window was not raised.
    // Raises the session's pane; parentKey is tried when key has no session (a conversation's subagent thread).
    bool focusSession(const QString &key, const QString &parentKey = {});
    void focusCurrent();
    // Replaceable for tests. Defaults use the focus service given at construction.
    // Is the user already looking at this session? Only Active suppresses its new alerts.
    std::function<platform::ActiveState(const Session &)> hostActive;
    std::function<hosts::FocusResult(const Session &)> bringForward;
    // The live identity of a session's agent process, for ending sessions whose agent exited (ProcessWatch).
    // Defaults to the platform's check; unset, sessions only expire.
    ProcessWatch::Identity processIdentity;
    // Where the pointer is; moving it counts as activity for wellness reminders.
    std::function<QPoint()> pointer;
    // A live interaction question replaces the matching status-only attention alert.
    std::function<bool(const QString &)> conversationQuestion;
    // Whether the screen is locked; while it is, nothing counts as activity and no reminder shows. Unset: never.
    std::function<bool()> locked;
    // Each accepted agent event that says which folder it runs in, so the todo list can follow the project.
    std::function<void(const Event &)> projectSeen;
    // A `agent-pet todo open|reload` message.
    std::function<void(const QString &)> todoCommand;
    // Tasks were ticked: the pet's `todo-done` moment with the remark, unless a session needs the user.
    void todoDone(const QString &remark);
    void todoCleared(const QString &remark); // The last open task of every list: `todo-clear`, likewise.
    // A finished task was opened again, or adding one took the todo lists past a load threshold: the pet's
    // `todo-undone` and `todo-heavy` moments, which play now or not at all.
    void todoUndone();
    void todoHeavy();
    // The todo lists' due tasks, which ask like the water and lunch reminders do. Unset: nothing rings.
    struct TodoSource {
        std::function<QVector<todo::Alarm>()> due; // Ringing now; only called while the screen is unlocked.
        std::function<void(const QString &key)> done, open;    // The reminder's Done button, and a click on its words.
        std::function<void(const QString &key, int minutes)> snooze;
        std::function<void(const QString &key)> letGo;         // Not to be asked again.
        std::function<QString()> morning;                      // The morning line still to be said today, or empty.
        std::function<void()> morningSaid;
        std::function<TaskRecap()> doneToday;                  // What was finished today, for the recap.
        std::function<TaskRecap(QDate from, QDate to)> doneBetween; // Finished on those days, both included.
    } todos;
    static QString bedtimeNote(); // Shown once a night when a turn finishes late.
    void remark(const QString &text) { say(text); } // A note in the pet's voice, such as what a restart applied.
    // The reminder whose note is showing, until it is answered or another note replaces it.
    QString reminder() const { return reminder_; }
    Nudges &nudges() { return nudges_; } // Which reminders were asked, and when they ask again.
    int restLeft() const { return restLeft_; } // Seconds left of an eye or movement break; 0 for none.
    void setRestTickMs(int ms) { rest_.setInterval(ms); } // One countdown second; tests shorten it.
signals:
    void bubblesChanged();
private:
    static constexpr qint64 lookIntervalMs = 1000;
    void lookAtRequests(qint64 now);
    void refreshAlerts();
    void withdrawReminders(qint64 now);
    void remind();
    void remindClockIn();
    TaskRecap tasksToday() const;
    TaskRecap tasksIn(const RecapPeriod &period) const;
    void remindTodos();
    void remindMorning();
    void snoozed(int minutes);
    void remindWellness(qint64 now);
    void syncBehavior(qint64 now); // What the monitor knows that decides when a reminder may show.
    void outcome(const behavior::Intent &intent, behavior::Outcome outcome);
    void answered();
    void putOff();
    void skipped();
    bool confirmable(const QString &reminder) const;
    void give(const QString &reminder); // Counts a reminder as given: its next interval, or tomorrow.
    void ask(const QString &reminder);
    void released(bool ignored); // The reminder on screen went away unanswered.
    bool quiet() const { return window_.quiet(now_); }
    void todoSurprise(const QString &trigger, const QString &key);
    void todoCelebrate(const QString &trigger, const QString &remark);
    bool react(const QString &trigger, qint64 stamp, qint64 now);
    void rest();
    void exercise();
    void stopRest();
    void dropReminder(); // Hides a shown reminder or countdown without counting it as answered.
    void say(const QString &text, const QString &details = {}, int ms = NoteBubble::defaultMs);
    bool shown(const Alert &alert) const;
    void layoutBubbles();
    PetWindow &window_;
    std::shared_ptr<hosts::FocusService> focus_;
    Sessions sessions_;
    ProcessWatch watch_;
    AlertQueue queue_;
    AlertBubble bubble_;
    NoteBubble note_; // The pet's own remarks: easter-egg reminders and the bedtime note.
    SessionList list_;
    RecapStore recapStore_;
    Recap recap_; // Persisted shortly after each change, and when monitoring stops.
    std::unique_ptr<Receiver> receiver_;
    QTimer timer_, rest_, recapTimer_;
    Nudges nudges_;
    QString reminder_, sessionPath_;
    QHash<QString, QString> todoRinging_; // Key to title, of the due tasks asking now.
    bool acted_ = false;                  // The note was answered with its button rather than a click on its words.
    QDate clockInDay_;
    QString restKind_; // "eyes" or "movement" while counting down.
    QPoint lastPointer_;
    int restLeft_ = 0;
    qint64 lastTurnMs_ = 0; // How long the latest finished turn ran, for a long-turn celebration.
    qint64 now_ = 0; // The time of the latest event or update, for what the runtime's outcomes change.
    quint64 heard_ = 0;
    qint64 looked_ = 0; // When open requests were last checked against the window the user is looking at.
    bool clockInAtStartup_ = true; // On later days, wait for activity if the pet was left running.
    bool observed_ = false, active_ = true;
};
}
