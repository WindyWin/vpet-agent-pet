#include "todos.h"
#include "i18n/contexts.h"
#include "pet_window.h"
#include <QDateTime>
#include <QDir>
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
    current_ = todo::Store::inbox;
    QDir().mkpath(folder);
    changes_.setSingleShot(true); changes_.setInterval(150);
    connect(&changes_, &QTimer::timeout, this, &TodoHub::reload);
    connect(&watcher_, &QFileSystemWatcher::fileChanged, &changes_, qOverload<>(&QTimer::start));
    connect(&watcher_, &QFileSystemWatcher::directoryChanged, &changes_, qOverload<>(&QTimer::start));
    connect(&window_, &PetWindow::todoRequested, this, &TodoHub::toggle);
    connect(&window_, &PetWindow::moved, this, [this] { if (panel_.isVisible()) layout(); });
    connect(&panel_, &TodoPanel::listChanged, this, [this](const QString &slug) { current_ = slug; count(); });
    connect(&panel_, &TodoPanel::changed, this, [this] { stale_ = true; watch(); count(); });
    connect(&panel_, &TodoPanel::linked, this, [this] { stale_ = true; follow(); count(); });
    connect(&panel_, &TodoPanel::notNow, this, [this](const QString &project) {
        notNow_.insert(project);
        current_ = panel_.list();
        count();
    });
    connect(&panel_, &TodoPanel::visibilityChanged, this, [this](bool visible) {
        window_.setWanderHold(visible, "todo");
        if (!visible) closed_ = clock();
    });
    connect(&panel_, &TodoPanel::ticked, this, &TodoHub::ticked);
    connect(&panel_, &TodoPanel::resized, this, [this] { if (panel_.isVisible()) layout(); });
    watch();
    count();
}
void TodoHub::ticked(int left) {
    const auto time = clock();
    if (time - celebrated_ < celebrateEveryMs) return;
    celebrated_ = time;
    if (celebrate) celebrate(left ? Pet::tr("Done! %1 to go.").arg(left) : Pet::tr("All done!"));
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
    if (recent_.folder.isEmpty()) return;
    const auto slug = matched_ = todo::match(store_.index(), recent_);
    if (!slug.isEmpty()) current_ = slug;
    else if (askable()) current_.clear();
    else current_ = panel_.list();
}
void TodoHub::count() {
    // While the panel is up, the chip counts what it shows.
    QString slug = current_;
    if (panel_.isVisible()) slug = panel_.asking() ? QString() : panel_.list();
    int open = 0;
    bool overdue = false;
    if (slug == TodoPanel::allLists) open = panel_.openCount();
    else if (!slug.isEmpty()) open = store_.load(slug).openCount();
    const auto time = now();
    for (const auto &task : dated())
        overdue = overdue || ((slug == TodoPanel::allLists || task.slug == slug) && task.due.overdue(time));
    window_.setTodoCount(open, overdue);
}
const QVector<todo::DueTask> &TodoHub::dated() {
    if (stale_) { dated_ = todo::dueTasks(store_); stale_ = false; }
    return dated_;
}
void TodoHub::toggle() {
    if (panel_.isVisible()) { panel_.close(); count(); return; }
    if (clock() - closed_ < 250) return; // The same click already closed it.
    open();
}
void TodoHub::open() {
    follow();
    if (current_.isEmpty() && askable()) {
        // The prompt has its own view of the pet's current project.
        panel_.askAbout(recent_);
    } else {
        panel_.showList(current_.isEmpty() ? panel_.list() : current_);
        panel_.reload();
    }
    layout();
    panel_.present();
    count();
}
void TodoHub::showList(const QString &slug) {
    panel_.leaveNote();
    panel_.showList(slug);
    panel_.reload();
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
    for (const auto &task : dated())
        if (reminderKey(task) == key) { showList(task.slug); return; }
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
void TodoHub::morningSaid() { schedule_.setMorningShown(now().date()); }
void TodoHub::command(const QString &command) {
    if (command == "open") toggle();
    else reload();
}
void TodoHub::reload() {
    stale_ = true;
    watch();
    if (panel_.isVisible()) panel_.reload();
    // Only a change of what the project matches moves the chip: a list the user picked stays picked.
    if (!recent_.folder.isEmpty() && todo::match(store_.index(), recent_) != matched_) follow();
    else if (current_ != todo::Store::inbox && current_ != TodoPanel::allLists && !current_.isEmpty()
             && !QFileInfo::exists(store_.path(current_))) current_ = todo::Store::inbox;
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
