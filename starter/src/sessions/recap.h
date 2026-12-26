#pragma once
#include "state.h"
#include <QDate>
#include <QJsonObject>
#include <QLocale>
#include <QMap>
#include <QString>
#include <QVector>
#include <functional>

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
// The same counters summed over a calendar month, kept far longer than the days. The totals' date is the month's
// first day; the longest run and wait are the month's longest.
struct RecapMonth {
    RecapDay totals;
    int activeDays = 0;   // Days with any agent work.
    QDate busiestDay;     // The day with the most finished turns, and how many.
    int busiestTurns = 0;
};
// Which longer recap: the last seven days up to today, this calendar month so far, or the whole month before.
enum class RecapSpan { Week, Month, LastMonth };
// A longer stretch, made from the kept days (a week) or the kept months, for its summary and card.
struct RecapPeriod {
    RecapSpan span = RecapSpan::Week;
    QDate from, to;        // Inclusive; `to` is today for the week and this month.
    RecapDay totals;       // Summed; its date is `from`.
    int activeDays = 0;
    QDate busiestDay;
    int busiestTurns = 0;
    QVector<QPair<QDate, int>> daily; // A week's turns per day, oldest first; empty for a month.
    int previousTurns = -1; // Turns in the stretch before (the 7 days before, or last month); -1 when not counted.
    QDate countedSince;    // Set when counting began after `from`, so the totals cover only part of the stretch.
    int days() const { return int(from.daysTo(to)) + 1; }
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
    // Days are enough for a week and the week before; months keep a year and the month a year ago.
    static constexpr int keepDays = 14, keepMonths = 13, maxProjects = 64;
    static constexpr qint64 longWaitMs = 10 * 60 * 1000;
    // Counts an accepted event; `session` is its record after the event, or null once it ended.
    // True when a counter changed.
    bool record(const Event &event, const Session *session, const QDate &day);
    RecapDay day(const QDate &date) const; // Empty counters for a day without any.
    const QVector<RecapDay> &days() const { return days_; }
    const QVector<RecapMonth> &months() const { return months_; }
    // The first day the month totals counted: their first event, or the oldest day kept when an older file was
    // read. Invalid before anything was counted.
    QDate since() const { return since_; }
    RecapPeriod period(RecapSpan span, const QDate &today) const;
    // "Last 7 days: 182 turns across 4 projects · 12 tasks done"
    static QString summary(const RecapPeriod &period, const TaskRecap &tasks = {});
    // Dates and weekdays are written in `locale`: the interface language's, which may not be the system's.
    static QString breakdown(const RecapPeriod &period, const TaskRecap &tasks = {}, const QLocale &locale = QLocale());
    static QString breakdownHtml(const RecapPeriod &period, const TaskRecap &tasks = {}, const QLocale &locale = QLocale());
    static QString title(RecapSpan span); // "Last 7 days", "This month", "Last month"
    // "Today: 38 turns across 3 projects · 4 tasks done · 2 approvals waited 10+ min · longest run 22 min"
    static QString summary(const RecapDay &day, const TaskRecap &tasks = {});
    // A few lines: turns per project, busiest first, then errors, approvals and the longest run, then the tasks done.
    static QString breakdown(const RecapDay &day, const TaskRecap &tasks = {});
    // The same as a small card for a bubble: Qt's rich text, with counts in a column and everything escaped.
    static QString breakdownHtml(const RecapDay &day, const TaskRecap &tasks = {});
    // A day's projects and tasks shown at most this many; the rest is "and N more".
    static constexpr int shownProjects = 6, shownTasks = 5, titleChars = 60, barPixels = 90;
    // The week and month cards are shorter: fewer projects and tasks, the rest counted.
    static constexpr int shownPeriodProjects = 4, shownPeriodTasks = 3;
    QJsonObject toJson() const;
    // Reads version 2, or version 1 (days only), whose months are then made from its days. False leaves `recap` unchanged.
    static bool fromJson(const QJsonObject &object, Recap &recap);
private:
    RecapDay &at(const QDate &date);
    RecapMonth &monthAt(const QDate &date);
    // Applies `change` to the day's counters and to its month's.
    void tally(const QDate &date, const std::function<void(RecapDay &)> &change);
    QVector<RecapDay> days_; // Oldest first, at most `keepDays`.
    QVector<RecapMonth> months_; // Oldest first, at most `keepMonths`.
    QDate since_;
    RecapDay discarded_;
    RecapMonth discardedMonth_;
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
