#pragma once
#include "store.h"
#include <QHash>
#include <QJsonObject>
#include <QSet>

// When the dated tasks of every list ask for attention (docs/adr/0066-todo-lists.md): which ring now, and what
// the morning line counts. What only the app needs to remember (snoozes, reminders given, the day of the last
// morning line) is kept in state.json, never in the user's files. Time is passed in.
namespace pet::todo {
struct DueTask {
    QString slug, title;
    Due due;
    // Names the task in state.json and on the reminder: the list and the title, ignoring case and spacing.
    QString key() const { return slug + '/' + title.simplified().toCaseFolded(); }
};
// Every open task with a date.
QVector<DueTask> dueTasks(const Store &store);
// A due task asking: what names it, and what the reminder calls it.
struct Alarm {
    QString key, title;
};
struct Morning {
    int today = 0, overdue = 0;
};
Morning morning(const QVector<DueTask> &tasks, const QDateTime &now);

// state.json: what only the app needs to remember, never the user's words. Each writer keeps the others' keys.
QJsonObject readState(const QString &folder);
void changeState(const QString &folder, const std::function<void(QJsonObject &)> &change);
// The lists opened last, newest first, those that are gone left out.
constexpr int recentCount = 3;
QStringList recentLists(const Store &store);
void noteRecentList(const Store &store, const QString &slug);

class Schedule {
public:
    // Checks further apart than this mean the pet was not watching (off, asleep or locked): what fell due meanwhile
    // does not ring, it only shows as overdue.
    static constexpr qint64 gapMs = 60 * 1000;
    explicit Schedule(const QString &folder);
    // The tasks ringing now, earliest first: those whose time, or snooze, passed while the pet was watching, until
    // they are answered. Call it often, and not while the screen is locked.
    QVector<DueTask> ringing(const QVector<DueTask> &tasks, const QDateTime &now);
    void answered(const QString &key); // Done, or asked as often as it will be.
    void snooze(const QString &key, const QDateTime &until);
    bool morningShown(QDate day) const { return morning_ == day; }
    void setMorningShown(QDate day);

private:
    struct Entry {
        QString due;       // The date it was about: a task given another date starts over.
        QDateTime snoozed; // Invalid for none.
        bool reminded = false;
    };
    void save() const;
    QString folder_;
    QHash<QString, Entry> entries_;
    QHash<QString, QString> dues_; // Key to date token, of the tasks seen last.
    QSet<QString> rung_;
    QDateTime watched_; // The last check.
    QDate morning_;
};
}
