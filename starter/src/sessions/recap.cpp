#include "recap.h"
#include "i18n/contexts.h"
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QSaveFile>
#include <algorithm>
#include <cmath>

namespace pet {
// Kept in recap.json as is; translated only when shown.
static const QString unknownProject = "Unknown project";
static QString projectFolder(const QString &path) {
    if (path.isEmpty()) return unknownProject;
    const auto cleaned = QDir::cleanPath(path);
    const auto name = QFileInfo(cleaned).fileName();
    return name.isEmpty() ? cleaned : name;
}
static QString shown(const QString &project) { return project == unknownProject ? Alerts::tr("Unknown project") : project; }
// English needs its singular; the many form takes the number as %1.
static QString count(qint64 n, const char *one, const char *many) { return n == 1 ? Pet::tr(one) : Pet::tr(many).arg(n); }
static QString turns(qint64 n) { return count(n, QT_TRANSLATE_NOOP("Pet", "1 turn"), QT_TRANSLATE_NOOP("Pet", "%1 turns")); }
static QString errors(qint64 n) { return count(n, QT_TRANSLATE_NOOP("Pet", "1 error"), QT_TRANSLATE_NOOP("Pet", "%1 errors")); }
static QString approvals(qint64 n) {
    return count(n, QT_TRANSLATE_NOOP("Pet", "1 approval"), QT_TRANSLATE_NOOP("Pet", "%1 approvals"));
}
static QString duration(qint64 ms) {
    const qint64 minutes = ms / 60000;
    if (minutes < 60) return Pet::tr("%1 min").arg(minutes);
    //: %1 = hours, %2 = minutes
    return minutes % 60 ? Pet::tr("%1 h %2 min").arg(minutes / 60).arg(minutes % 60) : Pet::tr("%1 h").arg(minutes / 60);
}
RecapDay &Recap::at(const QDate &date) {
    auto it = std::find_if(days_.begin(), days_.end(), [&](const RecapDay &d) { return d.date == date; });
    if (it != days_.end()) return *it;
    // A clock set back before every kept day counts into a day that is never kept.
    if (days_.size() >= keepDays && date < days_.first().date) { discarded_ = {}; discarded_.date = date; return discarded_; }
    if (days_.size() >= keepDays) days_.removeFirst();
    RecapDay day; day.date = date;
    return *days_.insert(std::upper_bound(days_.begin(), days_.end(), date,
                                          [](const QDate &d, const RecapDay &r) { return d < r.date; }), day);
}
static bool agentWork(const RecapDay &d) { return d.turns || d.errors || d.approvals; }
static QDate firstOfMonth(const QDate &date) { return QDate(date.year(), date.month(), 1); }
RecapMonth &Recap::monthAt(const QDate &date) {
    const auto first = firstOfMonth(date);
    auto it = std::find_if(months_.begin(), months_.end(), [&](const RecapMonth &m) { return m.totals.date == first; });
    if (it != months_.end()) return *it;
    if (months_.size() >= keepMonths && first < months_.first().totals.date) {
        discardedMonth_ = {}; discardedMonth_.totals.date = first; return discardedMonth_;
    }
    if (months_.size() >= keepMonths) months_.removeFirst();
    RecapMonth month; month.totals.date = first;
    return *months_.insert(std::upper_bound(months_.begin(), months_.end(), first,
                                            [](const QDate &d, const RecapMonth &m) { return d < m.totals.date; }), month);
}
void Recap::tally(const QDate &date, const std::function<void(RecapDay &)> &change) {
    auto &day = at(date);
    const bool idle = !agentWork(day); // A day whose only count so far is a wait has no agent work yet.
    change(day);
    auto &month = monthAt(date);
    change(month.totals);
    month.activeDays += idle && agentWork(day) && &day != &discarded_;
    if (day.turns > month.busiestTurns) { month.busiestTurns = day.turns; month.busiestDay = date; }
    if (!since_.isValid()) since_ = date;
}
RecapDay Recap::day(const QDate &date) const {
    for (const auto &d : days_) if (d.date == date) return d;
    RecapDay empty; empty.date = date; return empty;
}
bool Recap::record(const Event &e, const Session *s, const QDate &date) {
    const auto k = e.provider + QChar(0x1f) + e.session;
    bool changed = false;
    // An approval is answered once its session moves on; one that ends with the session was not.
    if (waiting_.contains(k) && (!s || s->state != "attention")) {
        const qint64 waited = std::max<qint64>(0, e.timestamp - waiting_.take(k));
        if (s) {
            tally(date, [&](RecapDay &d) { d.longWaits += waited >= longWaitMs; d.longestWaitMs = std::max(d.longestWaitMs, waited); });
            changed = true;
        }
    }
    if (!s) return changed;
    // Questions for the user ("input") are not approvals.
    if (e.kind == "attention" && e.reason != "input" && !waiting_.contains(k)) {
        if (waiting_.size() >= Sessions::maxSessions)
            waiting_.erase(std::min_element(waiting_.begin(), waiting_.end()));
        waiting_[k] = e.timestamp; tally(date, [](RecapDay &d) { ++d.approvals; });
        return true;
    }
    if (failure(e, s)) { tally(date, [](RecapDay &d) { ++d.errors; }); return true; }
    if (e.kind == "turn_finished" && !e.waiting) {
        const auto project = projectFolder(s->project);
        const qint64 ms = s->lastTurnMs;
        tally(date, [&](RecapDay &d) {
            ++d.turns; d.longestTurnMs = std::max(d.longestTurnMs, ms);
            if (d.projects.contains(project) || d.projects.size() < maxProjects) ++d.projects[project];
        });
        return true;
    }
    return changed;
}
static QString tasksDone(qint64 n) { return count(n, QT_TRANSLATE_NOOP("Pet", "1 task done"), QT_TRANSLATE_NOOP("Pet", "%1 tasks done")); }
static QString subtasksDone(qint64 n) {
    return count(n, QT_TRANSLATE_NOOP("Pet", "1 subtask done"), QT_TRANSLATE_NOOP("Pet", "%1 subtasks done"));
}
static QString projectsCount(qint64 n) { return count(n, QT_TRANSLATE_NOOP("Pet", "1 project"), QT_TRANSLATE_NOOP("Pet", "%1 projects")); }
static QString shortTitle(const QString &title) {
    const auto one = title.simplified();
    return one.size() > Recap::titleChars ? one.left(Recap::titleChars - 1) + QChar(0x2026) : one;
}
QString Recap::summary(const RecapDay &d, const TaskRecap &tasks) {
    if (!agentWork(d) && tasks.isEmpty()) return Pet::tr("No agent work yet today.");
    QStringList parts;
    if (agentWork(d)) {
        //: %1 = "3 turns", %2 = a project folder name
        parts << (d.projects.size() == 1 ? Pet::tr("Today: %1 in %2").arg(turns(d.turns), shown(d.projects.firstKey()))
                   //: %1 = "3 turns", %2 = "2 projects"
                   : d.projects.size() > 1 ? Pet::tr("Today: %1 across %2").arg(turns(d.turns), projectsCount(d.projects.size()))
                   : Pet::tr("Today: %1").arg(turns(d.turns)));
        if (tasks.done()) parts << tasksDone(tasks.done());
    } else if (tasks.done()) {
        parts << Pet::tr("Today: %1").arg(tasksDone(tasks.done()));
    } else {
        parts << Pet::tr("Today: %1").arg(subtasksDone(tasks.subtasks));
    }
    if (d.errors) parts << errors(d.errors);
    //: %1 = "2 approvals"
    if (d.longWaits) parts << Pet::tr("%1 waited 10+ min").arg(approvals(d.longWaits));
    else if (d.approvals) parts << approvals(d.approvals);
    //: %1 = a duration such as "1 h 5 min"
    if (d.longestTurnMs >= 60000) parts << Pet::tr("longest run %1").arg(duration(d.longestTurnMs));
    return parts.join(" · ");
}
namespace {
// One line of the breakdown. `value` is what a card puts in the column at the right; a bar's length is `bar` in
// percent of the busiest day.
struct Line {
    enum Kind { Title, Row, Note, Section, Item, More, Bar } kind;
    QString text, value;
    int bar = 0;
};
void addProjects(QVector<Line> &out, const QMap<QString, int> &counts) {
    QVector<QPair<QString, int>> projects;
    for (auto it = counts.begin(); it != counts.end(); ++it) projects.append({it.key(), it.value()});
    std::stable_sort(projects.begin(), projects.end(), [](const auto &a, const auto &b) { return a.second > b.second; });
    for (int i = 0; i < projects.size() && i < Recap::shownProjects; ++i)
        out.append({Line::Row, shown(projects[i].first), turns(projects[i].second)});
    if (projects.size() > Recap::shownProjects) {
        int rest = 0;
        for (int i = Recap::shownProjects; i < projects.size(); ++i) rest += projects[i].second;
        out.append({Line::More, Pet::tr("and %1 more projects").arg(projects.size() - Recap::shownProjects), turns(rest)});
    }
}
void addTotals(QVector<Line> &out, const RecapDay &d) {
    QStringList totals;
    if (d.errors) totals << errors(d.errors);
    //: %1 = "2 approvals", %2 = a duration such as "12 min"
    if (d.approvals) totals << (d.longestWaitMs >= 60000 ? Pet::tr("%1, longest wait %2").arg(approvals(d.approvals), duration(d.longestWaitMs))
                                                         : approvals(d.approvals));
    if (d.longestTurnMs >= 60000) totals << Pet::tr("longest run %1").arg(duration(d.longestTurnMs));
    if (!totals.isEmpty()) out.append({Line::Note, totals.join(" · "), {}});
}
void addTasks(QVector<Line> &out, const TaskRecap &tasks) {
    if (tasks.isEmpty()) return;
    out.append({Line::Section, tasks.done() ? tasksDone(tasks.done()) : subtasksDone(tasks.subtasks), {}});
    const int shownCount = qMin(int(tasks.titles.size()), Recap::shownTasks);
    for (int i = 0; i < shownCount; ++i) out.append({Line::Item, shortTitle(tasks.titles[i]), {}});
    if (shownCount && tasks.done() > shownCount) out.append({Line::More, Pet::tr("and %1 more tasks").arg(tasks.done() - shownCount), {}});
    if (tasks.done() && tasks.subtasks) out.append({Line::Note, subtasksDone(tasks.subtasks), {}});
}
QVector<Line> lines(const RecapDay &d, const TaskRecap &tasks) {
    QVector<Line> out{{Line::Title, Pet::tr("Today's recap"), {}}};
    addProjects(out, d.projects);
    if (d.projects.isEmpty() && tasks.isEmpty()) out.append({Line::Note, Pet::tr("No finished turns yet."), {}});
    addTotals(out, d);
    addTasks(out, tasks);
    return out;
}
QVector<Line> lines(const RecapPeriod &p, const TaskRecap &tasks, const QLocale &locale) {
    const auto shortDate = [&](const QDate &date) { return locale.toString(date, "d MMM"); };
    const auto dayName = [&](const QDate &date) { return locale.dayName(date.dayOfWeek(), QLocale::ShortFormat); };
    const auto &d = p.totals;
    QVector<Line> out{{Line::Title, Recap::title(p.span), {}}};
    out.append({Line::Note, shortDate(p.from) + QString::fromUtf8(" \u2013 ") + shortDate(p.to), {}});
    if (p.countedSince.isValid() && p.countedSince > p.from)
        //: %1 = a date such as "12 Dec"
        out.append({Line::Note, Pet::tr("Counted since %1").arg(shortDate(p.countedSince)), {}});
    if (agentWork(d)) {
        if (!p.daily.isEmpty()) { // A week: the turns of each day as bars.
            int most = 0;
            for (const auto &day : p.daily) most = qMax(most, day.second);
            for (const auto &day : p.daily)
                out.append({Line::Bar, dayName(day.first), QString::number(day.second), most ? day.second * 100 / most : 0});
        } else {
            const int days = int((p.countedSince.isValid() && p.countedSince > p.from ? p.countedSince : p.from).daysTo(p.to)) + 1;
            //: %1 = days with agent work, %2 = days in the month so far
            out.append({Line::Note, p.activeDays == 1 ? Pet::tr("Agent work on 1 of %1 days").arg(days)
                                                      : Pet::tr("Agent work on %1 of %2 days").arg(p.activeDays).arg(days), {}});
            if (p.busiestTurns)
                //: %1 = a weekday and date such as "Tue 3 Dec", %2 = "54 turns"
                out.append({Line::Note, Pet::tr("Busiest day %1, %2").arg(dayName(p.busiestDay) + " " + shortDate(p.busiestDay), turns(p.busiestTurns)), {}});
        }
    }
    addProjects(out, d.projects);
    if (d.projects.isEmpty() && tasks.isEmpty()) out.append({Line::Note, Pet::tr("No finished turns."), {}});
    addTotals(out, d);
    if (p.previousTurns >= 0) {
        if (p.span == RecapSpan::Week) {
            const int change = d.turns - p.previousTurns;
            //: %1 = "12 turns"
            out.append({Line::Note, change > 0 ? Pet::tr("%1 more than the 7 days before").arg(turns(change))
                                    //: %1 = "12 turns"
                                    : change < 0 ? Pet::tr("%1 fewer than the 7 days before").arg(turns(-change))
                                    : Pet::tr("As many turns as the 7 days before"), {}});
        } else {
            //: %1 = "412 turns"
            out.append({Line::Note, (p.span == RecapSpan::Month ? Pet::tr("Last month: %1") : Pet::tr("The month before: %1"))
                                        .arg(turns(p.previousTurns)), {}});
        }
    }
    addTasks(out, tasks);
    return out;
}
QString plain(const QVector<Line> &all) {
    QStringList out, bars;
    for (const auto &line : all) {
        if (line.kind == Line::Bar) { bars << line.text + " " + line.value; continue; }
        if (!bars.isEmpty()) out << bars.join(" · ");
        bars.clear();
        if (line.kind == Line::Item) out << QString(QChar(0x2713)) + " " + line.text;
        else out << (line.value.isEmpty() ? line.text : line.text + " · " + line.value);
    }
    if (!bars.isEmpty()) out << bars.join(" · ");
    return out.join('\n');
}
QString html(const QVector<Line> &all) {
    QString html;
    enum { NoTable, Rows, Bars } table = NoTable;
    const auto closeTable = [&] { if (table != NoTable) html += "</table>"; table = NoTable; };
    for (const auto &line : all) {
        const auto text = line.text.toHtmlEscaped(), value = line.value.toHtmlEscaped();
        if (line.kind == Line::Bar) {
            if (table != Bars) { closeTable(); html += "<table width='100%' cellspacing='0' cellpadding='1'>"; table = Bars; }
            // A filled cell as wide as the day's share of the busiest day; an empty day keeps its row.
            const int width = line.bar ? qMax(3, line.bar * Recap::barPixels / 100) : 0;
            const auto bar = width ? QString("<table cellspacing='0' cellpadding='0'><tr><td width='%1' bgcolor='#e0913f' "
                                             "style='font-size:6px'>&nbsp;</td></tr></table>").arg(width)
                                   : QString("&nbsp;");
            html += QString("<tr><td width='34'>%1</td><td>%2</td><td align='right' style='color:#8a4b12'>%3</td></tr>")
                        .arg(text, bar, value);
            continue;
        }
        if (line.kind == Line::Row || (line.kind == Line::More && !line.value.isEmpty())) {
            if (table != Rows) { closeTable(); html += "<table width='100%' cellspacing='0' cellpadding='1'>"; table = Rows; }
            html += QString("<tr><td>%1</td><td align='right' style='color:#8a4b12'>%2</td></tr>")
                        .arg(line.kind == Line::More ? "<i>" + text + "</i>" : text, value);
            continue;
        }
        closeTable();
        switch (line.kind) {
        case Line::Title: html += "<div style='color:#8a4b12'><b>" + text + "</b></div>"; break;
        case Line::Section: html += "<div style='margin-top:5px; color:#8a4b12'><b>" + text + "</b></div>"; break;
        case Line::Item: html += "<div><span style='color:#2b8a3e'>" + QString(QChar(0x2713)) + "</span> " + text + "</div>"; break;
        case Line::More: html += "<div style='color:#6b5643'><i>" + text + "</i></div>"; break;
        default: html += "<div style='color:#6b5643'>" + text + "</div>"; break;
        }
    }
    closeTable();
    return html;
}
}
QString Recap::breakdown(const RecapDay &d, const TaskRecap &tasks) { return plain(lines(d, tasks)); }
QString Recap::breakdownHtml(const RecapDay &d, const TaskRecap &tasks) { return html(lines(d, tasks)); }
QString Recap::breakdown(const RecapPeriod &p, const TaskRecap &tasks, const QLocale &locale) { return plain(lines(p, tasks, locale)); }
QString Recap::breakdownHtml(const RecapPeriod &p, const TaskRecap &tasks, const QLocale &locale) {
    return html(lines(p, tasks, locale));
}
QString Recap::title(RecapSpan span) {
    switch (span) {
    case RecapSpan::Week: return Pet::tr("Last 7 days");
    case RecapSpan::Month: return Pet::tr("This month");
    case RecapSpan::LastMonth: break;
    }
    return Pet::tr("Last month");
}
static QString activeDays(qint64 n) { return count(n, QT_TRANSLATE_NOOP("Pet", "1 active day"), QT_TRANSLATE_NOOP("Pet", "%1 active days")); }
QString Recap::summary(const RecapPeriod &p, const TaskRecap &tasks) {
    const auto &d = p.totals;
    if (!agentWork(d) && tasks.isEmpty())
        return p.span == RecapSpan::Week ? Pet::tr("No agent work in the last 7 days.")
             : p.span == RecapSpan::Month ? Pet::tr("No agent work yet this month.") : Pet::tr("No agent work last month.");
    const auto name = title(p.span);
    QStringList parts;
    if (agentWork(d)) {
        //: %1 = "Last 7 days" or "This month", %2 = "3 turns", %3 = a project folder name
        parts << (d.projects.size() == 1 ? Pet::tr("%1: %2 in %3").arg(name, turns(d.turns), shown(d.projects.firstKey()))
                   //: %1 = "Last 7 days" or "This month", %2 = "3 turns", %3 = "2 projects"
                   : d.projects.size() > 1 ? Pet::tr("%1: %2 across %3").arg(name, turns(d.turns), projectsCount(d.projects.size()))
                   //: %1 = "Last 7 days" or "This month", %2 = "3 turns"
                   : Pet::tr("%1: %2").arg(name, turns(d.turns)));
        if (tasks.done()) parts << tasksDone(tasks.done());
        parts << activeDays(p.activeDays);
    } else {
        parts << Pet::tr("%1: %2").arg(name, tasks.done() ? tasksDone(tasks.done()) : subtasksDone(tasks.subtasks));
    }
    if (d.errors) parts << errors(d.errors);
    return parts.join(" · ");
}
static void addInto(RecapDay &into, const RecapDay &d) {
    into.turns += d.turns; into.errors += d.errors; into.approvals += d.approvals; into.longWaits += d.longWaits;
    into.longestTurnMs = std::max(into.longestTurnMs, d.longestTurnMs); into.longestWaitMs = std::max(into.longestWaitMs, d.longestWaitMs);
    for (auto it = d.projects.begin(); it != d.projects.end(); ++it)
        if (into.projects.contains(it.key()) || into.projects.size() < Recap::maxProjects) into.projects[it.key()] += it.value();
}
RecapPeriod Recap::period(RecapSpan span, const QDate &today) const {
    RecapPeriod p; p.span = span;
    if (span == RecapSpan::Week) {
        p.from = today.addDays(-6); p.to = today;
        for (int i = 0; i < 7; ++i) p.daily.append({p.from.addDays(i), 0});
        int before = 0;
        for (const auto &d : days_) {
            if (d.date >= p.from.addDays(-7) && d.date < p.from) before += d.turns;
            if (d.date < p.from || d.date > p.to) continue;
            addInto(p.totals, d);
            p.activeDays += agentWork(d);
            p.daily[int(p.from.daysTo(d.date))].second = d.turns;
            if (d.turns > p.busiestTurns) { p.busiestTurns = d.turns; p.busiestDay = d.date; }
        }
        // The week before counts only once all of it was counted.
        if (since_.isValid() && since_ <= p.from.addDays(-7)) p.previousTurns = before;
    } else {
        const auto month = firstOfMonth(today);
        p.from = span == RecapSpan::Month ? month : month.addMonths(-1);
        p.to = span == RecapSpan::Month ? today : month.addDays(-1);
        const auto earlier = p.from.addMonths(-1);
        int before = 0;
        for (const auto &m : months_) {
            if (m.totals.date == earlier) before = m.totals.turns;
            if (m.totals.date != p.from) continue;
            addInto(p.totals, m.totals);
            p.activeDays = m.activeDays; p.busiestDay = m.busiestDay; p.busiestTurns = m.busiestTurns;
        }
        if (since_.isValid() && since_ <= earlier) p.previousTurns = before;
    }
    p.totals.date = p.from;
    if (since_.isValid() && since_ > p.from) p.countedSince = since_;
    return p;
}
static QJsonObject projectsJson(const QMap<QString, int> &projects) {
    QJsonObject out;
    for (auto it = projects.begin(); it != projects.end(); ++it) out[it.key()] = it.value();
    return out;
}
static QJsonObject countsJson(const RecapDay &d) {
    return {{"turns", d.turns}, {"errors", d.errors}, {"approvals", d.approvals}, {"long_waits", d.longWaits},
            {"longest_turn_ms", double(d.longestTurnMs)}, {"longest_wait_ms", double(d.longestWaitMs)},
            {"projects", projectsJson(d.projects)}};
}
QJsonObject Recap::toJson() const {
    QJsonArray days, months;
    for (const auto &d : days_) {
        auto o = countsJson(d); o["date"] = d.date.toString(Qt::ISODate);
        days.append(o);
    }
    for (const auto &m : months_) {
        auto o = countsJson(m.totals); o["month"] = m.totals.date.toString("yyyy-MM"); o["active_days"] = m.activeDays;
        if (m.busiestTurns) { o["busiest_day"] = m.busiestDay.toString(Qt::ISODate); o["busiest_turns"] = m.busiestTurns; }
        months.append(o);
    }
    QJsonObject out{{"version", 2}, {"days", days}, {"months", months}};
    if (since_.isValid()) out["since"] = since_.toString(Qt::ISODate);
    return out;
}
static bool whole(const QJsonValue &value, double high, qint64 &out) {
    const double n = value.toDouble(-1);
    if (!value.isDouble() || !std::isfinite(n) || n != std::floor(n) || n < 0 || n > high) return false;
    out = qint64(n); return true;
}
// The counters every day and month has.
static bool countsFrom(const QJsonObject &o, RecapDay &d) {
    qint64 turns, errors, approvals, longWaits;
    if (!o["projects"].isObject() || !whole(o["turns"], 2147483647, turns) || !whole(o["errors"], 2147483647, errors) ||
        !whole(o["approvals"], 2147483647, approvals) || !whole(o["long_waits"], 2147483647, longWaits) ||
        !whole(o["longest_turn_ms"], 9007199254740991.0, d.longestTurnMs) ||
        !whole(o["longest_wait_ms"], 9007199254740991.0, d.longestWaitMs))
        return false;
    d.turns = int(turns); d.errors = int(errors); d.approvals = int(approvals); d.longWaits = int(longWaits);
    const auto projects = o["projects"].toObject();
    if (projects.size() > Recap::maxProjects) return false;
    for (auto it = projects.begin(); it != projects.end(); ++it) {
        qint64 n;
        if (it.key().isEmpty() || it.key().size() > 256 || !whole(it.value(), 2147483647, n)) return false;
        d.projects[it.key()] = int(n);
    }
    return true;
}
bool Recap::fromJson(const QJsonObject &object, Recap &recap) {
    const int version = object["version"].toInt();
    if ((version != 1 && version != 2) || !object["days"].isArray() || (version == 2 && !object["months"].isArray())) return false;
    const auto days = object["days"].toArray();
    if (days.size() > keepDays) return false;
    Recap result;
    for (const auto &value : days) {
        const auto o = value.toObject();
        RecapDay d; d.date = QDate::fromString(o["date"].toString(), Qt::ISODate);
        if (!value.isObject() || !d.date.isValid() || (!result.days_.isEmpty() && d.date <= result.days_.last().date) || !countsFrom(o, d))
            return false;
        result.days_.append(d);
    }
    if (version == 1) {
        // Months begin with the days an older version kept, counted from the oldest of them.
        for (const auto &d : result.days_) {
            auto &m = result.monthAt(d.date);
            addInto(m.totals, d); m.activeDays += agentWork(d);
            if (d.turns > m.busiestTurns) { m.busiestTurns = d.turns; m.busiestDay = d.date; }
        }
        if (!result.days_.isEmpty()) result.since_ = result.days_.first().date;
        recap = result;
        return true;
    }
    const auto months = object["months"].toArray();
    if (months.size() > keepMonths) return false;
    for (const auto &value : months) {
        const auto o = value.toObject();
        RecapMonth m; m.totals.date = QDate::fromString(o["month"].toString() + "-01", Qt::ISODate);
        qint64 active = 0, busiest = 0;
        if (!value.isObject() || !m.totals.date.isValid() || o["month"].toString().size() != 7 ||
            (!result.months_.isEmpty() && m.totals.date <= result.months_.last().totals.date) || !countsFrom(o, m.totals) ||
            !whole(o["active_days"], m.totals.date.daysInMonth(), active))
            return false;
        if (o.contains("busiest_turns") || o.contains("busiest_day")) {
            m.busiestDay = QDate::fromString(o["busiest_day"].toString(), Qt::ISODate);
            if (!whole(o["busiest_turns"], m.totals.turns, busiest) || busiest == 0 || !m.busiestDay.isValid() ||
                firstOfMonth(m.busiestDay) != m.totals.date)
                return false;
        }
        m.activeDays = int(active); m.busiestTurns = int(busiest);
        result.months_.append(m);
    }
    if (object.contains("since")) {
        result.since_ = QDate::fromString(object["since"].toString(), Qt::ISODate);
        if (!result.since_.isValid()) return false;
    } else if (!result.days_.isEmpty() || !result.months_.isEmpty()) {
        return false; // Counts without the day counting began.
    }
    recap = result;
    return true;
}
Recap RecapStore::load() const {
    Recap recap;
    QFile file(path_);
    if (path_.isEmpty() || !file.open(QIODevice::ReadOnly) || file.size() > 1048576) return recap;
    Recap::fromJson(QJsonDocument::fromJson(file.readAll()).object(), recap);
    return recap;
}
bool RecapStore::save(const Recap &recap) const {
    if (path_.isEmpty() || !QDir().mkpath(QFileInfo(path_).absolutePath())) return false;
    QSaveFile file(path_);
    if (!file.open(QIODevice::WriteOnly)) return false;
    const auto bytes = QJsonDocument(recap.toJson()).toJson(QJsonDocument::Compact);
    return file.write(bytes) == bytes.size() && file.commit();
}
}
