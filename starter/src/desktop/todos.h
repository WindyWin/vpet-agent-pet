#pragma once
#include "todo_panel.h"
#include "todo/schedule.h"
#include "sessions/recap.h"
#include "sessions/state.h"
#include <QFileSystemWatcher>
#include <QObject>
#include <functional>

namespace pet {
class PetWindow;
// The todo lists beside the pet (docs/adr/0066-todo-lists.md, 0068): follows the project of the latest session,
// keeps the counter chip right, opens the panel and reports ticked tasks. Todo text goes nowhere else.
class TodoHub : public QObject {
    Q_OBJECT
public:
    static constexpr qint64 celebrateEveryMs = 10 * 1000; // Ticks closer together celebrate once.
    static constexpr qint64 resumeMs = 120 * 1000; // Reopened sooner, the panel is where it was left.
    TodoHub(PetWindow &window, const QString &folder, QObject *parent = nullptr);
    // An accepted agent event that says which folder it runs in.
    void sessionSeen(const Event &event);
    void toggle();
    void toggleList(const QString &slug); // On that list; closes when it is already there.
    void open();
    void command(const QString &command); // "open" or "open:<slug>" toggles, "reload" reads the files again.
    void reload();
    void stop(); // Before quitting: saves what was typed.
    // The tasks ringing now, as reminder keys. Called about once a second while the screen is unlocked: it also
    // moves the chip and the due labels along with the clock.
    QVector<todo::Alarm> due();
    void finish(const QString &key);                // Done on the reminder.
    void snooze(const QString &key, int minutes);   // 0: this time tomorrow.
    void letGo(const QString &key);                 // Not to be asked again.
    void showTask(const QString &key);              // Opens the overview on it.
    QString morningLine();                          // What is due today and overdue, if not said yet today.
    void morningSaid();
    TaskRecap doneToday() const; // Read from the files when asked, for the daily recap; never kept.
    TaskRecap doneBetween(QDate from, QDate to) const; // The same for the weekly and monthly recaps.
    TodoPanel &panel() { return panel_; }
    todo::Store &store() { return store_; }
    std::function<void(const QString &remark)> celebrate;
    std::function<void(const QString &remark)> cleared; // Every list is empty; `celebrate` when unset.
    std::function<void()> stumble;  // A finished task was opened again.
    std::function<void()> overload; // Adding a task took the load past a threshold.
    std::function<qint64()> clock; // Milliseconds; replaceable for tests.
    std::function<QDateTime()> now; // The wall clock; likewise.
private:
    void follow();        // Tells the panel the latest session's list, or the folder to ask about.
    bool askable() const; // It has none, and the user may be asked.
    void count();         // The chip: what is open in every list.
    int openTotal() const;
    void ticked(int left);
    void unticked();
    void added();
    const QVector<todo::DueTask> &dated(); // Read again after a change.
    void watch();
    void layout();
    PetWindow &window_;
    todo::Store store_;
    todo::Schedule schedule_;
    QVector<todo::DueTask> dated_;
    bool stale_ = true;
    qint64 minute_ = 0; // The minute the chip and the labels were last brought up to.
    TodoPanel panel_;
    QFileSystemWatcher watcher_;
    QTimer changes_;
    todo::Repo recent_;         // The folder of the latest session.
    QSet<QString> notNow_;      // Folders not to ask about until their next session.
    qint64 celebrated_ = -celebrateEveryMs;
    qint64 stumbled_ = -celebrateEveryMs; // Likewise for unticking.
    qint64 closed_ = -1;        // When the panel last hid; -1 before it ever did.
};
}
