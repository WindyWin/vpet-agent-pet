#pragma once
#include "todo_panel.h"
#include "todo/schedule.h"
#include "sessions/state.h"
#include <QFileSystemWatcher>
#include <QObject>
#include <functional>

namespace pet {
class PetWindow;
// The todo lists beside the pet (docs/adr/0066-todo-lists.md): follows the project of the latest session, keeps
// the counter chip right, opens the panel and reports ticked tasks. Todo text goes nowhere else.
class TodoHub : public QObject {
    Q_OBJECT
public:
    static constexpr qint64 celebrateEveryMs = 10 * 1000; // Ticks closer together celebrate once.
    TodoHub(PetWindow &window, const QString &folder, QObject *parent = nullptr);
    // An accepted agent event that says which folder it runs in.
    void sessionSeen(const Event &event);
    void toggle();
    void open();
    void command(const QString &command); // "open" toggles, "reload" reads the files again.
    void reload();
    void stop(); // Before quitting: saves what was typed.
    // The tasks ringing now, as reminder keys. Called about once a second while the screen is unlocked: it also
    // moves the chip and the due labels along with the clock.
    QVector<todo::Alarm> due();
    void finish(const QString &key);                // Done on the reminder.
    void snooze(const QString &key, int minutes);   // 0: this time tomorrow.
    void letGo(const QString &key);                 // Not to be asked again.
    void showTask(const QString &key);              // Opens its list.
    QString morningLine();                          // What is due today and overdue, if not said yet today.
    void morningSaid();
    TodoPanel &panel() { return panel_; }
    todo::Store &store() { return store_; }
    std::function<void(const QString &remark)> celebrate;
    std::function<qint64()> clock; // Milliseconds; replaceable for tests.
    std::function<QDateTime()> now; // The wall clock; likewise.
private:
    void follow();        // The list of the latest session's folder, when it has one.
    bool askable() const; // It has none, and the user may be asked.
    void count();
    void showList(const QString &slug);
    void ticked(int left);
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
    QString current_;           // The list the chip counts; empty for a project with none yet.
    QString matched_;           // What the recent folder matched when last looked.
    QSet<QString> notNow_;      // Folders not to ask about until their next session.
    qint64 celebrated_ = -celebrateEveryMs;
    qint64 closed_ = 0;         // When the panel last hid, so that the click which closed it does not reopen it.
};
}
