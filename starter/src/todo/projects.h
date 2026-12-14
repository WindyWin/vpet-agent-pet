#pragma once
#include <QString>
#include <QStringList>
#include <QVector>

// Which list a session's folder belongs to (docs/adr/0066-todo-lists.md). The `.git` files are read as text; no
// git process runs.
namespace pet::todo {
struct Repo {
    QString folder; // The folder asked about, cleaned; empty when none was given.
    QString root;   // The nearest folder with `.git`, or empty.
    QString main;   // The main repository folder: `root`, except in a worktree.
    QString remote; // The normalized `origin`, or empty.
    // What a list made for this folder is linked to and named after.
    QString home() const { return main.isEmpty() ? folder : main; }
};
struct ListInfo {
    QString slug, name, remote;
    QStringList folders;
};
struct Index {
    QVector<ListInfo> lists;
    QStringList ignored; // Folders the user does not want to be asked about.
};
// The text as a search compares it: no case and no accents, with "đ" as "d", so that "so bep" finds "Sổ Bếp".
QString foldForSearch(const QString &text);
QString cleanFolder(const QString &folder);
Repo inspect(const QString &folder);
// "git@github.com:you/x.git" and "https://github.com/you/x" are both "github.com/you/x"; empty for a remote
// that is a local path, which names nothing on another machine.
QString normalizeRemote(const QString &url);
// The slug of the list for this folder, or empty: a linked folder (the deepest one containing it), then the
// remote, then the main repository folder. The home folder and a drive's root match only themselves.
QString match(const Index &index, const Repo &repo);
bool ignored(const Index &index, const Repo &repo);
}
