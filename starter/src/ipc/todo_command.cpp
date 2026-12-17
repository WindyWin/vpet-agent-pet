#include "local.h"
#include "todo/store.h"
#include <QDateTime>
#include <QDir>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <cstdio>

// `agent-pet todo`: writes the list files itself, then tells a running pet. Output is plain English.
namespace pet {
namespace {
const char *usage =
    "Usage: agent-pet todo add [--list NAME] [--sub TEXT]... TEXT\n"
    "       agent-pet todo list [--list NAME | --all] [--json]\n"
    "       agent-pet todo done [--list NAME] NUMBER|TEXT\n"
    "       agent-pet todo open [--list NAME]\n"
    "Without --list, the list is the one of the current folder's project, else the inbox.";

int fail(const QString &message) {
    std::fprintf(stderr, "%s\n", qPrintable(message));
    return 1;
}
void print(const QString &line) { std::printf("%s\n", line.toUtf8().constData()); }
bool tell(const char *command, const QString &list = {}) {
    QString error;
    QJsonObject message{{"todo", command}};
    if (!list.isEmpty()) message.insert("list", list);
    return sendEvent(QJsonDocument(message).toJson(QJsonDocument::Compact), error);
}
// Open tasks in file order: the numbers `done` takes.
QVector<std::pair<QString, todo::Task>> openTasks(const todo::Document &document) {
    QVector<std::pair<QString, todo::Task>> open;
    for (const auto &group : document.groups())
        for (const auto &task : group.tasks)
            if (!task.done) open.append({group.name, task});
    return open;
}
int list(const todo::Store &store, const QStringList &slugs, bool json, bool headings) {
    QJsonArray lists;
    for (const auto &slug : slugs) {
        const auto open = openTasks(store.load(slug));
        QJsonArray tasks;
        if (!json && headings) print(store.name(slug) + ":");
        QString group;
        for (int i = 0; i < open.size(); ++i) {
            if (json) {
                const auto &task = open[i].second;
                QJsonObject entry{{"number", i + 1}, {"group", open[i].first}, {"title", task.title},
                                  {"important", task.important}};
                if (task.due.isValid()) entry.insert("due", task.due.token().mid(1));
                if (!task.subtasks.isEmpty()) {
                    QJsonArray subtasks;
                    for (const auto &sub : task.subtasks) subtasks.append(QJsonObject{{"title", sub.title}, {"done", sub.done}});
                    entry.insert("subtasks", subtasks);
                }
                tasks.append(entry);
                continue;
            }
            if (!open[i].first.isEmpty() && open[i].first != group) print(open[i].first);
            group = open[i].first;
            print(QString("%1. %2").arg(i + 1).arg(open[i].second.text));
            for (const auto &sub : open[i].second.subtasks) print(QString("    [%1] %2").arg(sub.done ? "x" : " ", sub.title));
        }
        if (!json && open.isEmpty()) print("No open tasks.");
        lists.append(QJsonObject{{"list", slug}, {"name", store.name(slug)}, {"tasks", tasks}});
    }
    if (json) print(QString::fromUtf8(QJsonDocument(lists).toJson(QJsonDocument::Compact)));
    return 0;
}
}
int todoCommand(const QStringList &args) {
    const auto action = args.value(2);
    QString chosen;
    bool all = false, json = false;
    QStringList words, subtasks;
    for (int i = 3; i < args.size(); ++i) {
        if (args[i] == "--") { words << args.mid(i + 1); break; }
        if (args[i] == "--sub" && action == "add" && i + 1 < args.size()) { subtasks << args[++i]; continue; }
        if (args[i] == "--list" && i + 1 < args.size() && chosen.isEmpty()) chosen = args[++i];
        else if (args[i] == "--all" && action == "list") all = true;
        else if (args[i] == "--json" && action == "list") json = true;
        else if (args[i].startsWith("--")) return fail(usage);
        else words << args[i];
    }
    if (action == "open") {
        if (!words.isEmpty()) return fail(usage);
        QString slug;
        if (!chosen.isEmpty()) {
            slug = todo::Store(todo::Store::defaultFolder()).find(chosen);
            if (slug.isEmpty()) return fail(QString("No list named \"%1\". `agent-pet todo list --all` shows them.").arg(chosen));
        }
        return tell("open", slug) ? 0 : fail("Agent Pet is not running.");
    }
    if (action != "add" && action != "list" && action != "done") return fail(usage);
    if ((action == "list") != words.isEmpty() || (all && !chosen.isEmpty())) return fail(usage);

    todo::Store store(todo::Store::defaultFolder());
    QString slug;
    if (chosen.isEmpty()) {
        slug = store.match(QDir::currentPath());
        if (slug.isEmpty()) slug = todo::Store::inbox;
    } else {
        slug = store.find(chosen);
        if (slug.isEmpty()) return fail(QString("No list named \"%1\". `agent-pet todo list --all` shows them.").arg(chosen));
    }
    if (action == "list") {
        QStringList slugs{slug};
        if (all) {
            slugs.clear();
            for (const auto &entry : store.index().lists) slugs << entry.slug;
            slugs << todo::Store::inbox;
        }
        return list(store, slugs, json, all || !json);
    }
    const auto text = words.join(' ').trimmed();
    if (action == "add") {
        if (text.isEmpty()) return fail(usage);
        const auto task = todo::canonical(todo::expandShorthands(text, QDateTime::currentDateTime()));
        // Checkbox lines under a task are its subtasks.
        QStringList boxes;
        for (const auto &sub : subtasks) boxes << "- [ ] " + sub.simplified();
        if (!store.edit(slug, [&](todo::Document &document) { return document.add(task, boxes.join('\n')); }))
            return fail("Could not add the task: " + store.error());
        print(QString("Added to %1: %2").arg(store.name(slug), task));
        for (const auto &sub : subtasks) print("    [ ] " + sub.simplified());
    } else {
        // A number, else the whole title, else the only title that contains the text.
        QString title, problem = QString("No open task in %1 matches \"%2\".").arg(store.name(slug), text);
        const bool changed = store.edit(slug, [&](todo::Document &document) {
            const auto open = openTasks(document);
            bool isNumber = false;
            const int number = text.toInt(&isNumber);
            QVector<todo::Task> found;
            if (isNumber && number >= 1 && number <= open.size()) found = {open[number - 1].second};
            else {
                for (const auto &entry : open)
                    if (entry.second.title.compare(text, Qt::CaseInsensitive) == 0
                        || entry.second.text.compare(text, Qt::CaseInsensitive) == 0) found.append(entry.second);
                if (found.isEmpty())
                    for (const auto &entry : open)
                        if (entry.second.title.contains(text, Qt::CaseInsensitive)) found.append(entry.second);
                // Two tasks of the same title are the same request; different ones are not.
                for (const auto &task : std::as_const(found))
                    if (task.title != found.first().title) {
                        problem = QString("\"%1\" matches more than one task; use its number from `agent-pet todo list`.").arg(text);
                        return false;
                    }
            }
            if (found.isEmpty()) return false;
            title = found.first().title;
            return document.setDone(found.first().line, true, QDate::currentDate());
        });
        if (!changed) return fail(store.error().isEmpty() ? problem : "Could not finish the task: " + store.error());
        print(QString("Done in %1: %2").arg(store.name(slug), title));
    }
    tell("reload"); // The pet also watches the files; this only makes it quicker.
    return 0;
}
}
