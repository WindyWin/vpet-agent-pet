#pragma once
#include "document.h"
#include "projects.h"
#include <functional>

// The todo folder: one Markdown file per list, projects.json and the archive. Every change reads the files again
// under a lock and writes atomically, so the pet, `agent-pet todo` and an editor can all write them.
namespace pet::todo {
// What a change did, so that it can be taken back while the files are still as it left them.
// How a picture in images/ is linked from a note.
QString imageLink(const QString &path);
// The pictures of the folder that the text links to, such as "images/api/review-pr-1.png".
QStringList linkedImages(const QString &text);
struct Undo {
    struct File {
        QString path;
        QByteArray before, after;
        bool existed = false, exists = false;
    };
    QVector<File> files;
    bool isEmpty() const { return files.isEmpty(); }
};
// What was finished on one day, for the recap: the top-level tasks with their titles, and how many subtasks.
struct Finished {
    QStringList titles; // In the order the lists have them, the lists in name order, the archive last.
    int subtasks = 0;
};
class Store {
public:
    static const QString inbox; // Tasks with no project.
    static QString defaultFolder(); // <AppData>/todo, for the application named agent-pet.
    explicit Store(QString folder) : folder_(std::move(folder)) {}
    QString folder() const { return folder_; }
    QString path(const QString &slug) const { return folder_ + '/' + slug + ".md"; }
    QString indexPath() const { return folder_ + "/projects.json"; }
    static bool validSlug(const QString &slug);
    // The linked lists and any .md file made by hand, by name; the inbox is not among them.
    Index index() const;
    QString name(const QString &slug) const; // The list's display name.
    // The list a slug or a name refers to, or empty.
    QString find(const QString &nameOrSlug) const;
    QString match(const QString &folder) const { return todo::match(index(), inspect(folder)); }
    // The tasks and subtasks ticked on `day` in the lists, the inbox and the archive (where cleared Done sections and
    // deleted lists go), by the dates the files hold.
    Finished finishedOn(QDate day) const { return finishedBetween(day, day); }
    Finished finishedBetween(QDate from, QDate to) const; // Both days included.
    // A list without a file yet reads as a new one: Now and Next.
    QByteArray read(const QString &slug) const;
    Document load(const QString &slug) const { return Document(read(slug)); }
    // Applies `change` to the list as it is on disk. False when `change` did nothing, when the file is no longer
    // `expected` (what the caller was looking at), or when it could not be written (error()).
    bool edit(const QString &slug, const std::function<bool(Document &)> &change, Undo *undo = nullptr,
              const QByteArray *expected = nullptr);
    bool write(const QString &slug, const QByteArray &data, const QByteArray *expected = nullptr);
    bool clearDone(const QString &slug, Undo *undo = nullptr);
    // A new list, linked to the repository or folder of `repo` when it has one. Returns its slug, or empty.
    QString create(const QString &name, const Repo &repo = {});
    bool link(const QString &slug, const QString &folder);
    bool unlinkFolder(const QString &slug, const QString &folder);
    bool unlinkRemote(const QString &slug);
    bool ignore(const QString &folder);
    bool rename(const QString &slug, const QString &name); // The display name; the file keeps its slug.
    bool merge(const QString &from, const QString &into, Undo *undo = nullptr);
    bool remove(const QString &slug, Undo *undo = nullptr); // The file moves to the archive.
    // Deletes the task on the line `find` gives, with its note.
    bool removeTask(const QString &slug, const std::function<int(const Document &)> &find, Undo *undo = nullptr);
    // Moves an open task, with its note, to another list: into the group of the same name, else where a new task
    // goes. Its pictures stay where they are, linked from the new list.
    bool moveTask(const QString &from, const std::function<int(const Document &)> &find, const QString &into,
                  Undo *undo = nullptr);
    // Files a picture as images/<list>/<task>-N.png and returns that path, relative to the folder; empty when it
    // could not be written. Added to `undo`, so that taking the change back takes the file too.
    QString addImage(const QString &slug, const QString &title, const QByteArray &png, Undo *undo = nullptr);
    // The file a link in a note names, or empty for one outside the folder's images.
    QString imagePath(const QString &link) const;
    // Removes the pictures no list mentions; those an archived list mentions move to archive/images, where its
    // links lead. Returns how many left images/.
    int cleanImages(Undo *undo = nullptr);
    bool undo(const Undo &undo);
    QString error() const { return error_; }

private:
    // Changes projects.json under the lock; a file from a newer version or a broken one is left alone.
    bool changeIndex(const std::function<bool(Index &)> &change);
    bool readIndex(Index &index) const;
    bool writeIndex(const Index &index);
    bool locked(const std::function<bool()> &work);
    bool save(const QString &path, const QByteArray &data);
    void keep(Undo *undo, const QStringList &paths) const; // Before a change.
    void kept(Undo *undo) const;                           // After it.
    // The pictures of `candidates` (paths like images/api/x.png) that no list mentions leave images/. Locked.
    int release(const QStringList &candidates, Undo *undo);
    QString uniqueSlug(const QString &name, const Index &index) const;
    QString archivePath(const QString &slug) const { return folder_ + "/archive/" + slug + ".md"; }
    bool archive(const QString &slug, const QByteArray &data);
    QString folder_;
    mutable QString error_;
};
}
