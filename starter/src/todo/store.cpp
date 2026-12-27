#include "store.h"
#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLockFile>
#include <QRegularExpression>
#include <QSaveFile>
#include <QStandardPaths>
#include <QThread>
#include <QUrl>
#include <algorithm>

namespace pet::todo {
const QString Store::inbox = QStringLiteral("inbox");
static constexpr int schema = 1;

static QByteArray emptyList() { return "## Now\n\n## Next\n"; }
static QByteArray contents(const QString &path, bool *exists = nullptr) {
    QFile file(path);
    const bool open = file.open(QIODevice::ReadOnly);
    if (exists) *exists = open;
    return open ? file.readAll() : QByteArray();
}
QString imageLink(const QString &path) {
    // Only what would end a Markdown link early; other letters stay readable.
    return "![](" + QString(path).replace('%', "%25").replace(' ', "%20").replace('(', "%28").replace(')', "%29") + ")";
}
QStringList linkedImages(const QString &text) {
    static const QRegularExpression link("\\]\\(\\s*(?:<(?:\\./)?(images/[^>\\n]+)>|(?:\\./)?(images/[^)\\s]+))");
    QStringList found;
    for (auto matches = link.globalMatch(text); matches.hasNext();) {
        const auto m = matches.next();
        const auto path = QUrl::fromPercentEncoding((m.captured(1) + m.captured(2)).toUtf8());
        if (!found.contains(path)) found << path;
    }
    return found;
}
QString Store::defaultFolder() { return QStandardPaths::writableLocation(QStandardPaths::AppDataLocation) + "/todo"; }
bool Store::validSlug(const QString &slug) {
    static const QRegularExpression unsafe("[/\\\\:*?\"<>|\\x00-\\x1f]|^\\.|[. ]$");
    static const QRegularExpression reserved("^(con|prn|aux|nul|com\\d|lpt\\d)(\\..*)?$", QRegularExpression::CaseInsensitiveOption);
    return !slug.isEmpty() && slug.size() <= 80 && !unsafe.match(slug).hasMatch() && !reserved.match(slug).hasMatch();
}
bool Store::readIndex(Index &index) const {
    index = {};
    bool exists = false;
    const auto data = contents(indexPath(), &exists);
    if (!exists) return true;
    const auto object = QJsonDocument::fromJson(data).object();
    if (object.value("schema_version").toInt() != schema) {
        error_ = "projects.json is not one this version can read";
        return false;
    }
    for (const auto &value : object.value("lists").toArray()) {
        const auto entry = value.toObject();
        ListInfo list{entry.value("slug").toString(), entry.value("name").toString(), entry.value("remote").toString(), {}};
        if (!validSlug(list.slug) || list.slug == inbox) continue;
        for (const auto &folder : entry.value("folders").toArray()) list.folders << folder.toString();
        if (list.name.isEmpty()) list.name = list.slug;
        index.lists.append(list);
    }
    for (const auto &folder : object.value("ignored").toArray()) index.ignored << folder.toString();
    return true;
}
Index Store::index() const {
    Index index;
    readIndex(index);
    // A .md file made by hand is a list too, with no folders.
    const auto files = QDir(folder_).entryList({"*.md"}, QDir::Files);
    for (const auto &file : files) {
        const auto slug = file.chopped(3);
        if (slug == inbox || !validSlug(slug)) continue;
        if (std::none_of(index.lists.begin(), index.lists.end(), [&](const ListInfo &l) { return l.slug == slug; }))
            index.lists.append({slug, slug, {}, {}});
    }
    std::sort(index.lists.begin(), index.lists.end(), [](const ListInfo &a, const ListInfo &b) {
        const int order = a.name.compare(b.name, Qt::CaseInsensitive);
        return order ? order < 0 : a.slug < b.slug;
    });
    return index;
}
QString Store::name(const QString &slug) const {
    for (const auto &list : index().lists)
        if (list.slug == slug) return list.name;
    return slug;
}
QString Store::find(const QString &nameOrSlug) const {
    if (nameOrSlug.compare(inbox, Qt::CaseInsensitive) == 0) return inbox;
    const auto lists = index().lists;
    for (const auto &list : lists) if (list.slug.compare(nameOrSlug, Qt::CaseInsensitive) == 0) return list.slug;
    for (const auto &list : lists) if (list.name.compare(nameOrSlug, Qt::CaseInsensitive) == 0) return list.slug;
    return {};
}
QByteArray Store::read(const QString &slug) const {
    bool exists = false;
    const auto data = contents(path(slug), &exists);
    return exists ? data : emptyList();
}
bool Store::save(const QString &path, const QByteArray &data) {
    if (!QDir().mkpath(QFileInfo(path).absolutePath())) { error_ = "Cannot create the todo folder"; return false; }
    // The replace can fail briefly on Windows while another process has the file open; retry before giving up.
    for (int attempt = 0; attempt < 5; ++attempt) {
        if (attempt) QThread::msleep(40);
        QSaveFile file(path);
        if (file.open(QIODevice::WriteOnly) && file.write(data) == data.size() && file.commit()) return true;
        error_ = file.errorString();
    }
    return false;
}
bool Store::locked(const std::function<bool()> &work) {
    error_.clear();
    if (!QDir().mkpath(folder_)) { error_ = "Cannot create the todo folder"; return false; }
    QLockFile lock(folder_ + "/.lock");
    if (!lock.tryLock(3000)) { error_ = "The todo folder is in use"; return false; }
    return work();
}
void Store::keep(Undo *undo, const QStringList &paths) const {
    if (!undo) return;
    undo->files.clear();
    for (const auto &path : paths) {
        Undo::File file;
        file.path = path;
        file.before = contents(path, &file.existed);
        undo->files.append(file);
    }
}
void Store::kept(Undo *undo) const {
    if (!undo) return;
    for (auto &file : undo->files) file.after = contents(file.path, &file.exists);
}
bool Store::undo(const Undo &undo) {
    return locked([&] {
        for (const auto &file : undo.files) {
            bool exists = false;
            const auto now = contents(file.path, &exists);
            if (exists != file.exists || now != file.after) { error_ = "The files changed since"; return false; }
        }
        for (const auto &file : undo.files) {
            if (file.existed) { if (!save(file.path, file.before)) return false; }
            else if (file.exists && !QFile::remove(file.path)) { error_ = "Cannot remove " + file.path; return false; }
        }
        return !undo.isEmpty();
    });
}
bool Store::edit(const QString &slug, const std::function<bool(Document &)> &change, Undo *undo, const QByteArray *expected) {
    if (!validSlug(slug)) return false;
    return locked([&] {
        const auto data = read(slug);
        if (expected && data != *expected) return false;
        Document document(data);
        if (!change(document)) return false;
        keep(undo, {path(slug)});
        if (!save(path(slug), document.bytes())) return false;
        kept(undo);
        return true;
    });
}
bool Store::write(const QString &slug, const QByteArray &data, const QByteArray *expected) {
    if (!validSlug(slug)) return false;
    return locked([&] {
        if (expected && read(slug) != *expected) return false;
        return save(path(slug), data);
    });
}
bool Store::archive(const QString &slug, const QByteArray &data) {
    auto old = contents(archivePath(slug));
    if (!old.isEmpty()) {
        if (!old.endsWith('\n')) old += '\n';
        old += '\n';
    }
    return save(archivePath(slug), old + data);
}
Finished Store::finishedBetween(QDate from, QDate to) const {
    Finished result;
    const auto within = [&](const QDate &day) { return day.isValid() && day >= from && day <= to; };
    const auto tally = [&](const Document &document) {
        for (const auto &group : document.groups())
            for (const auto &task : group.tasks) {
                if (task.done && within(task.doneOn)) result.titles.append(task.title);
                for (const auto &sub : task.subtasks) result.subtasks += sub.done && within(sub.doneOn);
            }
    };
    for (const auto &entry : index().lists) tally(load(entry.slug));
    tally(load(inbox));
    const QDir archived(folder_ + "/archive");
    for (const auto &name : archived.entryList({"*.md"}, QDir::Files, QDir::Name)) {
        QFile file(archived.filePath(name));
        if (file.open(QIODevice::ReadOnly)) tally(Document(file.readAll()));
    }
    return result;
}
bool Store::clearDone(const QString &slug, Undo *undo) {
    if (!validSlug(slug)) return false;
    return locked([&] {
        Document document(read(slug));
        const auto done = document.takeDone();
        if (done.isEmpty()) return false;
        keep(undo, {path(slug), archivePath(slug)});
        if (!archive(slug, done) || !save(path(slug), document.bytes())) return false;
        kept(undo);
        release(linkedImages(QString::fromUtf8(done)), undo);
        return true;
    });
}
bool Store::writeIndex(const Index &index) {
    QJsonArray lists, ignoredFolders;
    for (const auto &list : index.lists) {
        QJsonObject entry{{"slug", list.slug}, {"name", list.name}, {"folders", QJsonArray::fromStringList(list.folders)}};
        if (!list.remote.isEmpty()) entry["remote"] = list.remote;
        lists.append(entry);
    }
    ignoredFolders = QJsonArray::fromStringList(index.ignored);
    return save(indexPath(), QJsonDocument(QJsonObject{{"schema_version", schema}, {"lists", lists}, {"ignored", ignoredFolders}}).toJson());
}
bool Store::changeIndex(const std::function<bool(Index &)> &change) {
    return locked([&] {
        Index index;
        if (!readIndex(index)) return false;
        return change(index) && writeIndex(index);
    });
}
// The entry of a list, made for one that was a bare .md file until now.
static ListInfo *entry(Index &index, const QString &slug, const Store &store) {
    for (auto &list : index.lists) if (list.slug == slug) return &list;
    if (slug == Store::inbox || !Store::validSlug(slug) || !QFileInfo::exists(store.path(slug))) return nullptr;
    index.lists.append({slug, slug, {}, {}});
    return &index.lists.last();
}
QString Store::uniqueSlug(const QString &name, const Index &index) const {
    static const QRegularExpression unsafe("[/\\\\:*?\"<>|\\x00-\\x1f]+"), edges("^[. ]+|[. ]+$");
    auto base = QString(name).replace(unsafe, "-").remove(edges).left(60).remove(edges);
    if (!validSlug(base)) base = "list";
    const auto taken = [&](const QString &slug) {
        return slug.compare(inbox, Qt::CaseInsensitive) == 0 || QFileInfo::exists(path(slug))
            || std::any_of(index.lists.begin(), index.lists.end(),
                           [&](const ListInfo &l) { return l.slug.compare(slug, Qt::CaseInsensitive) == 0; });
    };
    auto slug = base;
    for (int n = 2; taken(slug); ++n) slug = base + '-' + QString::number(n);
    return slug;
}
// Takes the folder from every other list, so that one folder has one answer.
static void claim(Index &index, const QString &slug, const QString &folder) {
    for (auto &list : index.lists) if (list.slug != slug) list.folders.removeAll(folder);
    index.ignored.removeAll(folder);
}
QString Store::create(const QString &name, const Repo &repo) {
    const auto shown = name.simplified();
    if (shown.isEmpty()) return {};
    QString slug;
    changeIndex([&](Index &index) {
        slug = uniqueSlug(shown, index);
        ListInfo list{slug, shown, {}, {}};
        if (!repo.folder.isEmpty()) {
            list.folders << repo.home();
            const bool taken = std::any_of(index.lists.begin(), index.lists.end(),
                                           [&](const ListInfo &l) { return l.remote == repo.remote; });
            if (!taken) list.remote = repo.remote;
            claim(index, slug, repo.home());
        }
        if (!save(path(slug), emptyList())) { slug.clear(); return false; }
        index.lists.append(list);
        return true;
    });
    return error_.isEmpty() ? slug : QString();
}
bool Store::link(const QString &slug, const QString &folder) {
    const auto repo = inspect(folder);
    if (repo.folder.isEmpty()) return false;
    return changeIndex([&](Index &index) {
        auto *list = entry(index, slug, *this);
        if (!list) return false;
        // A worktree or a repository's root is remembered as the repository; a folder inside one, as itself.
        const auto linked = repo.folder == repo.root ? repo.main : repo.folder;
        if (!list->folders.contains(linked)) list->folders << linked;
        const bool taken = std::any_of(index.lists.begin(), index.lists.end(),
                                       [&](const ListInfo &l) { return l.remote == repo.remote; });
        if (list->remote.isEmpty() && !taken && repo.folder == repo.root) list->remote = repo.remote;
        claim(index, slug, linked);
        return true;
    });
}
bool Store::unlinkFolder(const QString &slug, const QString &folder) {
    return changeIndex([&](Index &index) {
        auto *list = entry(index, slug, *this);
        return list && list->folders.removeAll(folder) > 0;
    });
}
bool Store::unlinkRemote(const QString &slug) {
    return changeIndex([&](Index &index) {
        auto *list = entry(index, slug, *this);
        if (!list || list->remote.isEmpty()) return false;
        list->remote.clear();
        return true;
    });
}
bool Store::ignore(const QString &folder) {
    const auto clean = cleanFolder(folder);
    if (clean.isEmpty()) return false;
    return changeIndex([&](Index &index) {
        if (!index.ignored.contains(clean)) index.ignored << clean;
        return true;
    });
}
bool Store::rename(const QString &slug, const QString &name) {
    const auto shown = name.simplified();
    if (shown.isEmpty()) return false;
    return changeIndex([&](Index &index) {
        auto *list = entry(index, slug, *this);
        if (!list) return false;
        list->name = shown;
        return true;
    });
}
bool Store::merge(const QString &from, const QString &into, Undo *undo) {
    if (from == into || from == inbox || !validSlug(from) || !validSlug(into)) return false;
    return locked([&] {
        Index index;
        if (!readIndex(index) || !QFileInfo::exists(path(from))) return false;
        Document target(read(into));
        const auto source = read(from);
        target.merge(Document(source));
        QStringList folders;
        QString remote;
        for (int i = 0; i < index.lists.size(); ++i)
            if (index.lists[i].slug == from) {
                folders = index.lists[i].folders; remote = index.lists[i].remote;
                index.lists.removeAt(i);
                break;
            }
        if (into != inbox && (!folders.isEmpty() || !remote.isEmpty())) {
            auto *list = entry(index, into, *this);
            if (!list) { index.lists.append({into, into, {}, {}}); list = &index.lists.last(); }
            for (const auto &folder : folders) if (!list->folders.contains(folder)) list->folders << folder;
            if (list->remote.isEmpty()) list->remote = remote;
        }
        keep(undo, {path(from), path(into), indexPath(), archivePath(from)});
        // The whole of the old file is kept: only its tasks moved over.
        if (!archive(from, source) || !save(path(into), target.bytes()) || !writeIndex(index) || !QFile::remove(path(from)))
            return false;
        kept(undo);
        return true;
    });
}
bool Store::remove(const QString &slug, Undo *undo) {
    if (slug == inbox || !validSlug(slug)) return false;
    return locked([&] {
        Index index;
        if (!readIndex(index)) return false;
        for (int i = 0; i < index.lists.size(); ++i)
            if (index.lists[i].slug == slug) { index.lists.removeAt(i); break; }
        keep(undo, {path(slug), indexPath(), archivePath(slug)});
        const auto gone = contents(path(slug));
        if (QFileInfo::exists(path(slug)) && (!archive(slug, gone) || !QFile::remove(path(slug)))) return false;
        if (!writeIndex(index)) return false;
        kept(undo);
        release(linkedImages(QString::fromUtf8(gone)), undo);
        return true;
    });
}
bool Store::moveTask(const QString &from, const std::function<int(const Document &)> &find, const QString &into,
                     Undo *undo) {
    if (from == into || !validSlug(from) || !validSlug(into)) return false;
    return locked([&] {
        Document source(read(from)), target(read(into));
        const int line = find(source);
        bool added = false;
        for (const auto &group : source.groups())
            for (const auto &task : group.tasks)
                if (task.line == line && !task.done) added = target.add(task.text, task.body, group.name);
        if (!added || !source.remove(line)) return false;
        keep(undo, {path(from), path(into)});
        // The new place first: a failure then leaves the task twice rather than nowhere.
        if (!save(path(into), target.bytes()) || !save(path(from), source.bytes())) return false;
        kept(undo);
        return true;
    });
}
bool Store::removeTask(const QString &slug, const std::function<int(const Document &)> &find, Undo *undo) {
    if (!validSlug(slug)) return false;
    return locked([&] {
        Document document(read(slug));
        const int line = find(document);
        QString note;
        for (const auto &group : document.groups())
            for (const auto &task : group.tasks)
                if (task.line == line) note = task.body;
        if (line < 0 || !document.remove(line)) return false;
        keep(undo, {path(slug)});
        if (!save(path(slug), document.bytes())) return false;
        kept(undo);
        release(linkedImages(note), undo);
        return true;
    });
}
QString Store::imagePath(const QString &link) const {
    const auto relative = QDir::cleanPath(link);
    if (!relative.startsWith("images/") || relative.contains("/../") || relative.endsWith("/..")) return {};
    return folder_ + '/' + relative;
}
QString Store::addImage(const QString &slug, const QString &title, const QByteArray &png, Undo *undo) {
    if (!validSlug(slug) || png.isEmpty()) return {};
    static const QRegularExpression other("[^\\p{L}\\p{N}]+", QRegularExpression::UseUnicodePropertiesOption);
    static const QRegularExpression edges("^-+|-+$");
    auto name = title.normalized(QString::NormalizationForm_C).toLower().replace(other, "-").left(40).remove(edges);
    if (name.isEmpty()) name = "image";
    QString relative;
    locked([&] {
        for (int n = 1;; ++n) {
            relative = QString("images/%1/%2-%3.png").arg(slug, name, QString::number(n));
            // Nor a name a picture in the archive has: it may have to go there one day.
            if (!QFileInfo::exists(folder_ + '/' + relative) && !QFileInfo::exists(folder_ + "/archive/" + relative)) break;
        }
        if (!save(folder_ + '/' + relative, png)) { relative.clear(); return false; }
        if (undo) undo->files.append({folder_ + '/' + relative, {}, png, false, true});
        return true;
    });
    return relative;
}
int Store::release(const QStringList &candidates, Undo *undo) {
    if (candidates.isEmpty()) return 0;
    // What the Markdown files of a folder mention. Loose about spelling (percent escapes, backslashes, case,
    // Unicode form), so that a link written by hand keeps its picture.
    const auto spelled = [](QString text) { return text.replace('\\', '/').normalized(QString::NormalizationForm_C); };
    const auto mentions = [&](const QString &folder) {
        QString text;
        for (const auto &file : QDir(folder).entryInfoList({"*.md"}, QDir::Files))
            text += QString::fromUtf8(QByteArray::fromPercentEncoding(contents(file.absoluteFilePath()))) + '\n';
        return spelled(text);
    };
    const auto lists = mentions(folder_), archived = mentions(folder_ + "/archive");
    int count = 0;
    for (const auto &relative : candidates) {
        const auto file = imagePath(relative);
        if (file.isEmpty() || lists.contains(spelled(relative), Qt::CaseInsensitive)) continue;
        bool exists = false;
        const auto data = contents(file, &exists);
        if (!exists) continue;
        if (archived.contains(spelled(relative), Qt::CaseInsensitive)) {
            const auto kept = folder_ + "/archive/" + QDir::cleanPath(relative);
            bool had = false;
            const auto before = contents(kept, &had);
            if (!save(kept, data)) continue;
            if (undo) undo->files.append({kept, before, data, had, true});
        }
        if (!QFile::remove(file)) continue;
        if (undo) undo->files.append({file, data, {}, true, false});
        ++count;
    }
    return count;
}
int Store::cleanImages(Undo *undo) {
    int count = 0;
    if (undo) undo->files.clear();
    locked([&] {
        QStringList all;
        const QDir root(folder_);
        QDirIterator files(folder_ + "/images", {"*.png", "*.jpg", "*.jpeg", "*.gif", "*.webp", "*.bmp"},
                           QDir::Files | QDir::NoSymLinks, QDirIterator::Subdirectories);
        while (files.hasNext()) all << root.relativeFilePath(files.next());
        count = release(all, undo);
        return true;
    });
    return count;
}
}
