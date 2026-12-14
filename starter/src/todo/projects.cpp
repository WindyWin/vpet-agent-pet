#include "projects.h"
#include <QDir>
#include <QFile>
#include <QRegularExpression>
#include <QUrl>

namespace pet::todo {
#if defined(Q_OS_WIN) || defined(Q_OS_MACOS)
static constexpr Qt::CaseSensitivity pathCase = Qt::CaseInsensitive;
#else
static constexpr Qt::CaseSensitivity pathCase = Qt::CaseSensitive;
#endif

QString foldForSearch(const QString &text) {
    const auto parts = text.normalized(QString::NormalizationForm_D).toCaseFolded();
    QString folded;
    folded.reserve(parts.size());
    for (const auto c : parts) {
        if (c.category() == QChar::Mark_NonSpacing) continue;
        folded += c == QChar(0x0111) ? QChar('d') : c; // "đ" has no accent to take off.
    }
    return folded;
}
QString cleanFolder(const QString &folder) {
    if (folder.isEmpty() || !QDir::isAbsolutePath(folder)) return {};
    const auto canonical = QFileInfo(folder).canonicalFilePath(); // Empty when it no longer exists.
    return canonical.isEmpty() ? QDir::cleanPath(folder) : canonical;
}
static QByteArray head(const QString &path) {
    QFile file(path);
    if (!QFileInfo(path).isFile() || !file.open(QIODevice::ReadOnly)) return {};
    return file.read(64 * 1024);
}
static QString originUrl(const QString &config) {
    static const QRegularExpression section("^\\s*\\[\\s*(.*?)\\s*\\]");
    static const QRegularExpression url("^\\s*url\\s*=\\s*\"?(.*?)\"?\\s*$");
    bool origin = false;
    for (const auto &line : QString::fromUtf8(head(config)).split('\n')) {
        if (const auto m = section.match(line); m.hasMatch()) { origin = m.captured(1) == "remote \"origin\""; continue; }
        if (!origin) continue;
        if (const auto m = url.match(line); m.hasMatch()) return m.captured(1);
    }
    return {};
}
QString normalizeRemote(const QString &url) {
    QString host, path;
    static const QRegularExpression scp("^(?:[^@/\\\\]+@)?([^/\\\\:]{2,}):(?!//)(.*)$");
    if (url.contains("://")) {
        const QUrl parsed(url.trimmed());
        if (parsed.scheme() == "file") return {};
        host = parsed.host(); path = parsed.path();
    } else if (const auto m = scp.match(url.trimmed()); m.hasMatch()) {
        host = m.captured(1); path = m.captured(2);
    }
    while (path.startsWith('/')) path.remove(0, 1);
    while (path.endsWith('/')) path.chop(1);
    if (path.endsWith(".git")) path.chop(4);
    return host.isEmpty() || path.isEmpty() ? QString() : host.toLower() + "/" + path;
}
Repo inspect(const QString &folder) {
    Repo repo;
    repo.folder = cleanFolder(folder);
    if (repo.folder.isEmpty()) return repo;
    QString directory = repo.folder;
    while (!QFileInfo::exists(directory + "/.git")) {
        const auto parent = QFileInfo(directory).path();
        if (parent == directory) return repo;
        directory = parent;
    }
    repo.root = repo.main = directory;
    QString gitDirectory = directory + "/.git", common = gitDirectory;
    if (QFileInfo(gitDirectory).isFile()) { // A worktree or a submodule.
        const auto line = QString::fromUtf8(head(gitDirectory)).section('\n', 0, 0).trimmed();
        if (!line.startsWith("gitdir:")) return repo;
        gitDirectory = common = QDir::cleanPath(QDir(directory).absoluteFilePath(line.mid(7).trimmed()));
        const auto shared = QString::fromUtf8(head(gitDirectory + "/commondir")).trimmed();
        if (!shared.isEmpty()) {
            common = QDir::cleanPath(QDir(gitDirectory).absoluteFilePath(shared));
            if (common.endsWith("/.git")) repo.main = cleanFolder(common.chopped(5));
        }
    }
    repo.remote = normalizeRemote(originUrl(common + "/config"));
    return repo;
}
static bool sameFolder(const QString &a, const QString &b) { return a.compare(b, pathCase) == 0; }
QString match(const Index &index, const Repo &repo) {
    if (repo.folder.isEmpty()) return {};
    const auto home = cleanFolder(QDir::homePath());
    QString found; int deepest = 0;
    for (const auto &list : index.lists)
        for (const auto &linked : list.folders) {
            const auto folder = cleanFolder(linked);
            const bool inside = sameFolder(repo.folder, folder)
                || (!sameFolder(folder, home) && !QDir(folder).isRoot() && repo.folder.startsWith(folder + '/', pathCase));
            if (!folder.isEmpty() && inside && folder.size() > deepest) { deepest = folder.size(); found = list.slug; }
        }
    if (!found.isEmpty()) return found;
    if (!repo.remote.isEmpty())
        for (const auto &list : index.lists)
            if (list.remote == repo.remote) return list.slug;
    if (!repo.main.isEmpty())
        for (const auto &list : index.lists)
            for (const auto &linked : list.folders)
                if (sameFolder(cleanFolder(linked), repo.main)) return list.slug;
    return {};
}
bool ignored(const Index &index, const Repo &repo) {
    for (const auto &folder : index.ignored) {
        const auto clean = cleanFolder(folder);
        if (sameFolder(clean, repo.folder) || (!repo.main.isEmpty() && sameFolder(clean, repo.main))) return true;
    }
    return false;
}
}
