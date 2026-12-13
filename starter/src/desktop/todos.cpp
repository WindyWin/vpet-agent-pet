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
    : QObject(parent), window_(window), store_(folder), panel_(store_) {
    clock = steady;
    current_ = todo::Store::inbox;
    QDir().mkpath(folder);
    changes_.setSingleShot(true); changes_.setInterval(150);
    connect(&changes_, &QTimer::timeout, this, &TodoHub::reload);
    connect(&watcher_, &QFileSystemWatcher::fileChanged, &changes_, qOverload<>(&QTimer::start));
    connect(&watcher_, &QFileSystemWatcher::directoryChanged, &changes_, qOverload<>(&QTimer::start));
    connect(&window_, &PetWindow::todoRequested, this, &TodoHub::toggle);
    connect(&window_, &PetWindow::moved, this, [this] { if (panel_.isVisible()) layout(); });
    connect(&panel_, &TodoPanel::listChanged, this, [this](const QString &slug) { current_ = slug; count(); });
    connect(&panel_, &TodoPanel::changed, this, [this] { watch(); count(); });
    connect(&panel_, &TodoPanel::linked, this, [this] { follow(); count(); });
    connect(&panel_, &TodoPanel::notNow, this, [this](const QString &project) {
        notNow_.insert(project);
        current_ = panel_.list();
        count();
    });
    connect(&panel_, &TodoPanel::visibilityChanged, this, [this](bool visible) {
        window_.setWanderHold(visible, "todo");
        if (!visible) closed_ = clock();
    });
    connect(&panel_, &TodoPanel::ticked, this, [this](int left) {
        const auto now = clock();
        if (now - celebrated_ < celebrateEveryMs) return;
        celebrated_ = now;
        if (celebrate) celebrate(left ? Pet::tr("Done! %1 to go.").arg(left) : Pet::tr("All done!"));
    });
    watch();
    count();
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
    int open = 0;
    // While the panel is up, the chip counts what it shows.
    if (panel_.isVisible()) open = panel_.asking() ? 0 : panel_.openCount();
    else if (current_ == TodoPanel::allLists) open = panel_.openCount();
    else if (!current_.isEmpty()) open = store_.load(current_).openCount();
    window_.setTodoCount(open);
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
void TodoHub::command(const QString &command) {
    if (command == "open") toggle();
    else reload();
}
void TodoHub::reload() {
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
