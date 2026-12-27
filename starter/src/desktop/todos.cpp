#include "todos.h"
#include "i18n/contexts.h"
#include "pet_window.h"
#include <QDateTime>
#include <QDir>
#include <QJsonObject>
#include <QElapsedTimer>
#include <QFileInfo>

namespace pet {
static qint64 steady() {
    static QElapsedTimer timer = [] { QElapsedTimer t; t.start(); return t; }();
    return timer.elapsed();
}

TodoHub::TodoHub(PetWindow &window, const QString &folder, QObject *parent)
    : QObject(parent), window_(window), store_(folder), schedule_(folder), panel_(store_) {
    clock = steady;
    now = [] { return QDateTime::currentDateTime(); };
    panel_.now = [this] { return now(); };
    QDir().mkpath(folder);
    changes_.setSingleShot(true); changes_.setInterval(150);
    connect(&changes_, &QTimer::timeout, this, &TodoHub::reload);
    connect(&watcher_, &QFileSystemWatcher::fileChanged, &changes_, qOverload<>(&QTimer::start));
    connect(&watcher_, &QFileSystemWatcher::directoryChanged, &changes_, qOverload<>(&QTimer::start));
    connect(&window_, &PetWindow::todoRequested, this, &TodoHub::toggle);
    connect(&window_, &PetWindow::moved, this, [this] { if (panel_.isVisible()) layout(); });
    connect(&panel_, &TodoPanel::changed, this, [this] { stale_ = true; watch(); count(); });
    connect(&panel_, &TodoPanel::linked, this, [this] { stale_ = true; follow(); count(); });
    connect(&panel_, &TodoPanel::notNow, this, [this](const QString &project) {
        notNow_.insert(project);
        follow();
    });
    connect(&panel_, &TodoPanel::visibilityChanged, this, [this](bool visible) {
        window_.setWanderHold(visible, "todo");
        if (!visible) closed_ = clock();
    });
    connect(&panel_, &TodoPanel::ticked, this, &TodoHub::ticked);
    connect(&panel_, &TodoPanel::unticked, this, &TodoHub::unticked);
    connect(&panel_, &TodoPanel::added, this, &TodoHub::added);
    connect(&panel_, &TodoPanel::resized, this, [this] { if (panel_.isVisible()) layout(); });
    watch();
    count();
}
void TodoHub::ticked(int left) {
    const auto time = clock();
    // Emptying every list is bigger news than a tick, so it does not wait out the one before.
    if (!left && cleared && !openTotal()) {
        celebrated_ = time;
        stumbled_ = -celebrateEveryMs;
        cleared(Pet::tr("Nothing left on any list!"));
        return;
    }
    if (time - celebrated_ < celebrateEveryMs) return;
    celebrated_ = time;
    stumbled_ = -celebrateEveryMs; // The latest of the two always shows.
    if (celebrate) celebrate(left ? Pet::tr("Done! %1 to go.").arg(left) : Pet::tr("All done!"));
}
void TodoHub::unticked() {
    const auto time = clock();
    if (time - stumbled_ < celebrateEveryMs) return;
    stumbled_ = time;
    celebrated_ = -celebrateEveryMs;
    if (stumble) stumble();
}
// Once a day for each level, and only when the user's own adding crosses it: not on start-up, a reload or an undo.
int TodoHub::openTotal() const {
    int open = store_.load(todo::Store::inbox).openCount();
    for (const auto &list : store_.index().lists) open += store_.load(list.slug).openCount();
    return open;
}
void TodoHub::added() {
    const int open = openTotal();
    const int level = TodoPanel::loadLevel(open);
    if (level <= TodoPanel::loadLevel(open - 1)) return;
    const auto today = now().date().toString(Qt::ISODate);
    const auto shown = todo::readState(store_.folder()).value("heavy_shown").toObject();
    if (shown.value("day").toString() == today && shown.value("level").toInt() >= level) return;
    todo::changeState(store_.folder(), [&](QJsonObject &state) {
        state.insert("heavy_shown", QJsonObject{{"day", today}, {"level", level}});
    });
    if (overload) overload();
}
void TodoHub::sessionSeen(const Event &event) {
    const bool starts = event.kind == "session_start";
    // Tool events of parallel sessions would flip the list back and forth; a prompt says where the user is.
    if (!starts && event.kind != "prompt" && !recent_.folder.isEmpty()) return;
    if (!event.parent.isEmpty()) return;
    recent_ = todo::inspect(event.project);
    if (starts) notNow_.remove(recent_.home());
    follow();
    count();
}
bool TodoHub::askable() const {
    if (recent_.folder.isEmpty() || notNow_.contains(recent_.home())) return false;
    const auto index = store_.index();
    return todo::match(index, recent_).isEmpty() && !todo::ignored(index, recent_);
}
void TodoHub::follow() {
    const auto list = recent_.folder.isEmpty() ? QString() : todo::match(store_.index(), recent_);
    panel_.setSession(list, askable() ? recent_ : todo::Repo());
}
void TodoHub::count() {
    int open = 0, lists = 0, overdue = 0;
    QStringList slugs{todo::Store::inbox};
    for (const auto &list : store_.index().lists) slugs << list.slug;
    for (const auto &slug : std::as_const(slugs)) {
        const int here = store_.load(slug).openCount();
        open += here; lists += here > 0;
    }
    const auto time = now();
    for (const auto &task : dated()) overdue += task.due.overdue(time);
    window_.setTodoCount(open, overdue, lists);
}
const QVector<todo::DueTask> &TodoHub::dated() {
    if (stale_) { dated_ = todo::dueTasks(store_); stale_ = false; }
    return dated_;
}
void TodoHub::toggle() {
    if (panel_.isVisible()) { panel_.close(); return; }
    if (closed_ >= 0 && clock() - closed_ < 250) return; // The same click already closed it.
    open();
}
// Back where it was when closed a moment ago, else on the overview.
void TodoHub::open() {
    follow();
    if (!panel_.isVisible()) {
        if (closed_ >= 0 && clock() - closed_ < resumeMs) panel_.resume();
        else if (!panel_.showOverview(true)) panel_.reload(); // Unsaved text in conflict stays on screen.
    }
    layout();
    panel_.present();
    count();
}
static QString reminderKey(const todo::DueTask &task) { return "todo:" + task.key(); }
QVector<todo::Alarm> TodoHub::due() {
    const auto time = now();
    const auto minute = time.toSecsSinceEpoch() / 60;
    if (minute != minute_) {
        minute_ = minute; stale_ = true;
        count();
        if (panel_.isVisible()) panel_.reload(); // "Today 15:00" turns overdue.
    }
    // The schedule watches even with reminders off, so that turning them on does not ring what already passed.
    const auto ringing = schedule_.ringing(dated(), time);
    QVector<todo::Alarm> result;
    if (window_.todoReminders())
        for (const auto &task : ringing) result.append({reminderKey(task), task.title});
    return result;
}
void TodoHub::finish(const QString &key) {
    for (const auto &task : dated()) {
        if (reminderKey(task) != key) continue;
        int left = 0;
        const auto slug = task.slug;
        if (!store_.edit(slug, [&](todo::Document &document) {
                for (const auto &group : document.groups())
                    for (const auto &open : group.tasks)
                        if (!open.done && todo::DueTask{slug, open.title, open.due}.key() == task.key() && open.due == task.due) {
                            if (!document.setDone(open.line, true, now().date())) return false;
                            left = document.openCount();
                            return true;
                        }
                return false;
            })) return;
        schedule_.answered(task.key());
        stale_ = true;
        reload();
        ticked(left);
        return;
    }
}
void TodoHub::snooze(const QString &key, int minutes) {
    for (const auto &task : dated()) {
        if (reminderKey(task) != key) continue;
        const auto time = now();
        const auto until = minutes > 0 ? time.addSecs(minutes * 60) : QDateTime(time.date().addDays(1), task.due.time);
        schedule_.snooze(task.key(), until);
        return;
    }
}
void TodoHub::letGo(const QString &key) {
    for (const auto &task : dated())
        if (reminderKey(task) == key) { schedule_.answered(task.key()); return; }
}
void TodoHub::showTask(const QString &key) {
    for (const auto &task : dated()) {
        if (reminderKey(task) != key) continue;
        const auto slug = task.slug, title = task.title;
        open();
        panel_.reveal(slug, title);
        return;
    }
}
QString TodoHub::morningLine() {
    const auto time = now();
    if (!window_.todoReminders() || schedule_.morningShown(time.date())) return {};
    stale_ = true;
    const auto count = todo::morning(dated(), time);
    if (!count.today && !count.overdue) { schedule_.setMorningShown(time.date()); return {}; } // Nothing to say today.
    if (!count.overdue)
        return count.today == 1 ? Pet::tr("1 task due today.") : Pet::tr("%1 tasks due today.").arg(count.today);
    if (!count.today)
        return count.overdue == 1 ? Pet::tr("1 task overdue.") : Pet::tr("%1 tasks overdue.").arg(count.overdue);
    //: %1 = the number due today, %2 = the number overdue
    return count.today == 1 ? Pet::tr("1 task due today, %1 overdue.").arg(count.overdue)
                            : Pet::tr("%1 tasks due today, %2 overdue.").arg(count.today).arg(count.overdue);
}
TaskRecap TodoHub::doneToday() const {
    const auto finished = store_.finishedOn(now().date());
    return {finished.titles, finished.subtasks};
}
TaskRecap TodoHub::doneBetween(QDate from, QDate to) const {
    const auto finished = store_.finishedBetween(from, to);
    return {finished.titles, finished.subtasks};
}
void TodoHub::morningSaid() { schedule_.setMorningShown(now().date()); }
void TodoHub::command(const QString &command) {
    if (command == "open") toggle();
    else if (command.startsWith("open:")) toggleList(command.mid(5));
    else reload();
}
// Straight to one list, for a shortcut of its own: a second press closes it.
void TodoHub::toggleList(const QString &slug) {
    bool known = slug == todo::Store::inbox;
    for (const auto &list : store_.index().lists) known = known || list.slug == slug;
    if (!known) return;
    if (panel_.isVisible() && panel_.list() == slug) { panel_.close(); return; }
    if (!panel_.isVisible()) open();
    panel_.leaveNote();
    if (panel_.showList(slug)) panel_.present();
}
void TodoHub::reload() {
    stale_ = true;
    watch();
    follow();
    if (panel_.isVisible()) panel_.reload();
    count();
}
// The folder for new, renamed and deleted files; each file for edits in place. An atomic save replaces the file,
// which drops its watch, so they are added again after every change.
void TodoHub::watch() {
    QStringList paths;
    if (QDir(store_.folder()).exists()) paths << store_.folder();
    for (const auto &name : QDir(store_.folder()).entryList({"*.md", "projects.json"}, QDir::Files))
        paths << store_.folder() + '/' + name;
    const auto watched = watcher_.files() + watcher_.directories();
    for (const auto &path : watched) paths.removeAll(path);
    if (!paths.isEmpty()) watcher_.addPaths(paths);
}
void TodoHub::layout() {
    if (window_.dragged()) return;
    panel_.place(window_.figure(), window_.screenAreas());
}
void TodoHub::stop() {
    panel_.stashUnsaved();
    panel_.hide();
}
}
