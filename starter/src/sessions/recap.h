#pragma once
#include "state.h"
#include <QDate>
#include <QJsonObject>
#include <QMap>
#include <QString>
#include <QVector>

namespace pet {
// What the agents did on one local day. Only counts and project folder names: never prompts,
// tools or commands.
struct RecapDay {
    QDate date;
    int turns = 0, errors = 0, approvals = 0;
    int longWaits = 0; // Approvals answered after `Recap::longWaitMs` or more.
    qint64 longestTurnMs = 0, longestWaitMs = 0;
    QMap<QString, int> projects; // Finished turns per project folder name.
};
// The tasks finished today, as the todo lists say when the recap is shown. Never stored: the recap file keeps
// counts of agent work only, and the titles come from the user's own files each time.
struct TaskRecap {
    QStringList titles; // Top-level tasks, in the order the lists have them.
    int subtasks = 0;   // Subtasks ticked today, whether or not their task is done.
    int total = 0;      // How many tasks, for a recap without their titles (a notification); else the titles are counted.
    int done() const { return qMax(total, int(titles.size())); }
    bool isEmpty() const { return done() == 0 && subtasks == 0; }
};
// Daily counters for the pet's recap, built from the events `Sessions` accepted. Turns, errors and
// approval requests count on the day they arrive; a wait counts on the day it is answered.
class Recap {
public:
    static constexpr int keepDays = 14, maxProjects = 64;
    static constexpr qint64 longWaitMs = 10 * 60 * 1000;
    // Counts an accepted event; `session` is its record after the event, or null once it ended.
    // True when a counter changed.
    bool record(const Event &event, const Session *session, const QDate &day);
    RecapDay day(const QDate &date) const; // Empty counters for a day without any.
    const QVector<RecapDay> &days() const { return days_; }
    // "Today: 38 turns across 3 projects · 4 tasks done · 2 approvals waited 10+ min · longest run 22 min"
    static QString summary(const RecapDay &day, const TaskRecap &tasks = {});
    // A few lines: turns per project, busiest first, then errors, approvals and the longest run, then the tasks done.
    static QString breakdown(const RecapDay &day, const TaskRecap &tasks = {});
    // The same as a small card for a bubble: Qt's rich text, with counts in a column and everything escaped.
    static QString breakdownHtml(const RecapDay &day, const TaskRecap &tasks = {});
    // A day's projects and tasks shown at most this many; the rest is "and N more".
    static constexpr int shownProjects = 6, shownTasks = 5, titleChars = 60;
    QJsonObject toJson() const;
    static bool fromJson(const QJsonObject &object, Recap &recap); // False leaves `recap` unchanged.
private:
    RecapDay &at(const QDate &date);
    QVector<RecapDay> days_; // Oldest first, at most `keepDays`.
    RecapDay discarded_;
    QMap<QString, qint64> waiting_; // Session key → when its approval request arrived. In memory only.
};
// recap.json beside preferences.json, written atomically. Only the pet writes it.
class RecapStore {
public:
    explicit RecapStore(QString path) : path_(std::move(path)) {}
    Recap load() const; // Empty when missing or invalid; the next save replaces an invalid file.
    bool save(const Recap &recap) const;
    QString path() const { return path_; }
private:
    QString path_;
};
}
