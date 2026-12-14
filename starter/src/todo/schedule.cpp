#include "schedule.h"
#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>
#include <algorithm>

namespace pet::todo {
static constexpr int schema = 1;

QVector<DueTask> dueTasks(const Store &store) {
    QStringList slugs{Store::inbox};
    for (const auto &list : store.index().lists) slugs << list.slug;
    QVector<DueTask> found;
    for (const auto &slug : std::as_const(slugs)) {
        const auto document = store.load(slug);
        for (const auto &group : document.groups())
            for (const auto &task : group.tasks)
                if (!task.done && task.due.isValid()) found.append({slug, task.title, task.due});
    }
    return found;
}
Morning morning(const QVector<DueTask> &tasks, const QDateTime &now) {
    Morning count;
    for (const auto &task : tasks) {
        if (task.due.overdue(now)) ++count.overdue;
        else if (task.due.date == now.date()) ++count.today;
    }
    return count;
}

QJsonObject readState(const QString &folder) {
    QFile file(folder + "/state.json");
    if (!file.open(QIODevice::ReadOnly)) return {};
    // It only holds conveniences: a broken or newer file is started afresh.
    const auto object = QJsonDocument::fromJson(file.readAll()).object();
    return object.value("schema_version").toInt() == schema ? object : QJsonObject();
}
void changeState(const QString &folder, const std::function<void(QJsonObject &)> &change) {
    auto object = readState(folder);
    change(object);
    object.insert("schema_version", schema);
    QDir().mkpath(folder);
    QSaveFile file(folder + "/state.json");
    if (file.open(QIODevice::WriteOnly)) { file.write(QJsonDocument(object).toJson()); file.commit(); }
}
QStringList recentLists(const Store &store) {
    QStringList found;
    for (const auto &value : readState(store.folder()).value("recent_lists").toArray()) {
        const auto slug = value.toString();
        if (found.size() < recentCount && !found.contains(slug) && Store::validSlug(slug)
            && (slug == Store::inbox || !store.find(slug).isEmpty()))
            found << slug;
    }
    return found;
}
void noteRecentList(const Store &store, const QString &slug) {
    auto lists = recentLists(store);
    if (lists.value(0) == slug) return;
    lists.removeAll(slug);
    lists.prepend(slug);
    while (lists.size() > recentCount) lists.removeLast();
    changeState(store.folder(), [&](QJsonObject &state) { state.insert("recent_lists", QJsonArray::fromStringList(lists)); });
}

Schedule::Schedule(const QString &folder) : folder_(folder) {
    const auto object = readState(folder_);
    morning_ = QDate::fromString(object.value("morning").toString(), Qt::ISODate);
    const auto tasks = object.value("tasks").toObject();
    for (auto it = tasks.begin(); it != tasks.end(); ++it) {
        const auto entry = it.value().toObject();
        entries_.insert(it.key(), {entry.value("due").toString(),
                                   QDateTime::fromString(entry.value("snoozed_until").toString(), Qt::ISODate),
                                   entry.value("reminded").toBool()});
    }
}
void Schedule::save() const {
    QJsonObject tasks;
    for (auto it = entries_.begin(); it != entries_.end(); ++it) {
        QJsonObject entry{{"due", it->due}};
        if (it->snoozed.isValid()) entry.insert("snoozed_until", it->snoozed.toString(Qt::ISODate));
        if (it->reminded) entry.insert("reminded", true);
        tasks.insert(it.key(), entry);
    }
    changeState(folder_, [&](QJsonObject &object) {
        object.insert("tasks", tasks);
        if (morning_.isValid()) object.insert("morning", morning_.toString(Qt::ISODate));
    });
}
QVector<DueTask> Schedule::ringing(const QVector<DueTask> &tasks, const QDateTime &now) {
    const bool watching = watched_.isValid() && watched_ <= now && watched_.msecsTo(now) <= gapMs;
    const auto since = watching ? watched_ : now;
    watched_ = now;
    dues_.clear();
    QVector<std::pair<QDateTime, DueTask>> found;
    QSet<QString> rung;
    for (const auto &task : tasks) {
        const auto key = task.key(), token = task.due.token();
        if (dues_.contains(key)) continue; // Two tasks of one title share their reminder.
        dues_.insert(key, token);
        auto entry = entries_.value(key);
        if (entry.due != token) entry = {token, {}, false};
        const auto at = entry.snoozed.isValid() ? entry.snoozed : task.due.moment();
        if (entry.reminded || !at.isValid() || at > now) continue;
        if (at > since || rung_.contains(key)) { rung.insert(key); found.append({at, task}); }
    }
    rung_ = rung;
    // Entries for tasks that are gone, done or given another date go.
    bool pruned = false;
    for (auto it = entries_.begin(); it != entries_.end();) {
        if (dues_.value(it.key()) == it->due) ++it;
        else { it = entries_.erase(it); pruned = true; }
    }
    if (pruned) save();
    std::stable_sort(found.begin(), found.end(), [](const auto &a, const auto &b) { return a.first < b.first; });
    QVector<DueTask> result;
    for (const auto &pair : std::as_const(found)) result.append(pair.second);
    return result;
}
void Schedule::answered(const QString &key) {
    rung_.remove(key);
    if (!dues_.contains(key)) return;
    entries_.insert(key, {dues_.value(key), {}, true});
    save();
}
void Schedule::snooze(const QString &key, const QDateTime &until) {
    rung_.remove(key);
    if (!dues_.contains(key)) return;
    entries_.insert(key, {dues_.value(key), until, false});
    save();
}
void Schedule::setMorningShown(QDate day) {
    if (morning_ == day) return;
    morning_ = day;
    save();
}
}
