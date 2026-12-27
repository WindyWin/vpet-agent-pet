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
    enum Kind { Title, Row, Note, Section, Item, More, Bar, Stat, Heading, Footer } kind;
    QString text, value;
    int bar = 0;
    // A colour for a week or month card: each figure, section and project gets its own, so they tell apart at a
    // glance. The day's card stays plain.
    enum Tone { Plain, Orange, Green, Blue, Red, Purple } tone = Plain;
};
struct Colours { const char *ink, *fill; };
Colours colours(Line::Tone tone) {
    switch (tone) {
    case Line::Orange: return {"#b85a12", "#fbe3c8"};
    case Line::Green: return {"#2b7a3e", "#dff0da"};
    case Line::Blue: return {"#2f5f9e", "#dde8f6"};
    case Line::Red: return {"#b23b2a", "#f9dcd6"};
    case Line::Purple: return {"#7a4a9e", "#ece0f4"};
    case Line::Plain: break;
    }
    return {"#8a4b12", "#f1e6da"};
}
void addProjects(QVector<Line> &out, const QMap<QString, int> &counts, int shownCount = Recap::shownProjects, bool coloured = false) {
    QVector<QPair<QString, int>> projects;
    for (auto it = counts.begin(); it != counts.end(); ++it) projects.append({it.key(), it.value()});
    std::stable_sort(projects.begin(), projects.end(), [](const auto &a, const auto &b) { return a.second > b.second; });
    static const Line::Tone tones[] = {Line::Blue, Line::Purple, Line::Green, Line::Orange};
    for (int i = 0; i < projects.size() && i < shownCount; ++i)
        out.append({Line::Row, shown(projects[i].first), turns(projects[i].second), 0, coloured ? tones[i % 4] : Line::Plain});
    if (projects.size() > shownCount) {
        int rest = 0;
        for (int i = shownCount; i < projects.size(); ++i) rest += projects[i].second;
        out.append({Line::More, Pet::tr("and %1 more projects").arg(projects.size() - shownCount), turns(rest)});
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
// A longer stretch reads as a dashboard: a header with its dates, a row of figures, then short sections
// (the days, the projects, the tasks), and the rest in one quiet line at the bottom.
QVector<Line> lines(const RecapPeriod &p, const TaskRecap &tasks, const QLocale &locale) {
    const auto shortDate = [&](const QDate &date) { return locale.toString(date, "d MMM"); };
    const auto dayName = [&](const QDate &date) { return locale.dayName(date.dayOfWeek(), QLocale::ShortFormat); };
    const auto &d = p.totals;
    QVector<Line> out{{Line::Title, Recap::title(p.span), shortDate(p.from) + QString::fromUtf8(" \u2013 ") + shortDate(p.to)}};
    const bool partial = p.countedSince.isValid() && p.countedSince > p.from;
    //: %1 = a date such as "12 Dec"
    if (partial) out.append({Line::Note, Pet::tr("Counted since %1").arg(shortDate(p.countedSince)), {}});
    if (!agentWork(d) && tasks.isEmpty()) {
        out.append({Line::Note, Pet::tr("No finished turns."), {}});
    } else {
        // The figures: turns, days with work, tasks, and the stretch before.
        out.append({Line::Stat, d.turns == 1 ? Pet::tr("turn") : Pet::tr("turns"), QString::number(d.turns), 0, Line::Orange});
        const int days = int((partial ? p.countedSince : p.from).daysTo(p.to)) + 1;
        out.append({Line::Stat, Pet::tr("days active"), QString("%1/%2").arg(p.activeDays).arg(qMax(days, 1)), 0, Line::Green});
        if (tasks.done())
            out.append({Line::Stat, tasks.done() == 1 ? Pet::tr("task done") : Pet::tr("tasks done"), QString::number(tasks.done()), 0, Line::Blue});
        else if (tasks.subtasks)
            out.append({Line::Stat, tasks.subtasks == 1 ? Pet::tr("subtask done") : Pet::tr("subtasks done"), QString::number(tasks.subtasks), 0,
                        Line::Blue});
        if (p.previousTurns >= 0) {
            if (p.span == RecapSpan::Week) {
                const int change = d.turns - p.previousTurns;
                out.append({Line::Stat, Pet::tr("vs 7 days before"),
                            change > 0 ? "+" + QString::number(change) : change < 0 ? QString(QChar(0x2212)) + QString::number(-change)
                                                                                   : QString::fromUtf8("\u00b10"),
                            0, change > 0 ? Line::Green : change < 0 ? Line::Red : Line::Plain});
            } else {
                out.append({Line::Stat, p.span == RecapSpan::Month ? Pet::tr("last month") : Pet::tr("month before"),
                            QString::number(p.previousTurns), 0, Line::Purple});
            }
        }
    }
    if (agentWork(d) && !p.daily.isEmpty()) { // A week: the turns of each day as bars.
        out.append({Line::Heading, Pet::tr("Per day"), {}, 0, Line::Orange});
        int most = 0;
        for (const auto &day : p.daily) most = qMax(most, day.second);
        for (const auto &day : p.daily)
            out.append({Line::Bar, dayName(day.first), QString::number(day.second), most ? day.second * 100 / most : 0});
    }
    if (!d.projects.isEmpty()) {
        out.append({Line::Heading, Pet::tr("Projects"), {}, 0, Line::Blue});
        addProjects(out, d.projects, Recap::shownPeriodProjects, true);
    }
    if (tasks.done()) {
        out.append({Line::Heading, Pet::tr("Tasks done"), {}, 0, Line::Green});
        const int shownCount = qMin(int(tasks.titles.size()), Recap::shownPeriodTasks);
        for (int i = 0; i < shownCount; ++i) out.append({Line::Item, shortTitle(tasks.titles[i]), {}});
        if (shownCount && tasks.done() > shownCount) out.append({Line::More, Pet::tr("and %1 more tasks").arg(tasks.done() - shownCount), {}});
    }
    // Everything else, briefly: errors, approvals, the longest run and, for a month, its busiest day.
    QStringList rest;
    if (d.approvals) rest << approvals(d.approvals);
    if (d.longestTurnMs >= 60000) rest << Pet::tr("longest run %1").arg(duration(d.longestTurnMs));
    //: %1 = a weekday and date such as "Tue 3 Dec", %2 = its number of turns
    if (p.daily.isEmpty() && p.busiestTurns) rest << Pet::tr("busiest %1 (%2)").arg(dayName(p.busiestDay) + " " + shortDate(p.busiestDay)).arg(p.busiestTurns);
    // Errors lead the line, in red.
    if (d.errors || !rest.isEmpty()) out.append({Line::Footer, rest.join(" · "), d.errors ? errors(d.errors) : QString(), 0, Line::Red});
    return out;
}
QString plain(const QVector<Line> &all) {
    QStringList out, run;
    Line::Kind runKind = Line::Bar;
    const auto flush = [&] { if (!run.isEmpty()) out << run.join(" · "); run.clear(); };
    for (const auto &line : all) {
        // Figures and a week's days each read as one line.
        if (line.kind == Line::Bar || line.kind == Line::Stat) {
            if (run.isEmpty() || runKind != line.kind) { flush(); runKind = line.kind; }
            run << (line.kind == Line::Stat ? line.value + " " + line.text : line.text + " " + line.value);
            continue;
        }
        flush();
        if (line.kind == Line::Heading) continue; // The lines under it say what they are.
        if (line.kind == Line::Footer) {
            QStringList parts;
            if (!line.value.isEmpty()) parts << line.value;
            if (!line.text.isEmpty()) parts << line.text;
            out << parts.join(" · ");
            continue;
        }
        if (line.kind == Line::Item) out << QString(QChar(0x2713)) + " " + line.text;
        else out << (line.value.isEmpty() ? line.text : line.text + " · " + line.value);
    }
    flush();
    return out.join('\n');
}
QString html(const QVector<Line> &all) {
    static const QString accent = "#8a4b12", muted = "#6b5643", quiet = "#a0785a";
    QString html;
    // The figures share the width evenly, so their labels line up whatever their length.
    const int stats = int(std::count_if(all.begin(), all.end(), [](const Line &line) { return line.kind == Line::Stat; }));
    enum { NoTable, Rows, Bars, Stats } table = NoTable;
    const auto closeTable = [&] {
        if (table == Stats) html += "</tr>";
        if (table != NoTable) html += "</table>";
        table = NoTable;
    };
    const auto openTable = [&](decltype(table) kind, const QString &start) {
        if (table == kind) return;
        closeTable(); html += start; table = kind;
    };
    for (const auto &line : all) {
        const auto text = line.text.toHtmlEscaped(), value = line.value.toHtmlEscaped();
        switch (line.kind) {
        case Line::Stat: // A figure over its label, side by side with the others.
        {
            // Each figure on a tile of its own colour.
            openTable(Stats, "<table width='100%' cellspacing='3' cellpadding='3' style='margin-top:4px'><tr>");
            const auto c = colours(line.tone);
            html += QString("<td align='center' valign='top' width='%5%' bgcolor='%6'><span style='font-size:15pt; font-weight:600; color:%1'>%2</span>"
                            "<br><span style='font-size:8pt; color:%3'>%4</span></td>")
                        .arg(c.ink, value, muted, text).arg(100 / qMax(stats, 1)).arg(c.fill);
        }
            continue;
        case Line::Bar: {
            openTable(Bars, "<table width='100%' cellspacing='0' cellpadding='1'>");
            // A filled cell as wide as the day's share of the busiest day; an empty day keeps its row.
            const int width = line.bar ? qMax(3, line.bar * Recap::barPixels / 100) : 0;
            // The busiest day stands out; the others are lighter.
            const auto bar = width ? QString("<table cellspacing='0' cellpadding='0'><tr><td width='%1' bgcolor='%2' "
                                             "style='font-size:6px'>&nbsp;</td></tr></table>").arg(width).arg(line.bar == 100 ? "#d9822b" : "#f3bd86")
                                   : QString("&nbsp;");
            html += QString("<tr><td width='34' style='color:%4'>%1</td><td>%2</td><td align='right' style='color:%5'>%3</td></tr>")
                        .arg(text, bar, value, muted, accent);
            continue;
        }
        case Line::Row:
            openTable(Rows, "<table width='100%' cellspacing='0' cellpadding='1'>");
            if (line.tone != Line::Plain) {
                const auto ink = QString(colours(line.tone).ink);
                html += QString("<tr><td><span style='color:%3'>%4</span> %1</td><td align='right' style='color:%3'>%2</td></tr>")
                            .arg(text, value, ink, QString(QChar(0x25cf)));
            } else {
                html += QString("<tr><td>%1</td><td align='right' style='color:%3'>%2</td></tr>").arg(text, value, accent);
            }
            continue;
        case Line::More:
            if (!line.value.isEmpty()) {
                openTable(Rows, "<table width='100%' cellspacing='0' cellpadding='1'>");
                html += QString("<tr><td style='color:%3'><i>%1</i></td><td align='right' style='color:%3'>%2</td></tr>").arg(text, value, muted);
                continue;
            }
            break;
        default: break;
        }
        closeTable();
        switch (line.kind) {
        case Line::Title:
            html += value.isEmpty() ? "<div style='color:" + accent + "'><b>" + text + "</b></div>"
                                    : QString("<table width='100%' cellspacing='0' cellpadding='0'><tr><td style='color:%3'><b>%1</b></td>"
                                              "<td align='right' style='color:%4; font-size:8pt'>%2</td></tr></table>").arg(text, value, accent, muted);
            break;
        case Line::Heading:
            html += QString("<div style='margin-top:8px; font-size:8pt; color:%2'><span style='color:%3'>%4</span> <b>%1</b></div>")
                        .arg(text.toUpper(), quiet, colours(line.tone).ink, QString(QChar(0x25a0)));
            break;
        case Line::Section: html += "<div style='margin-top:5px; color:" + accent + "'><b>" + text + "</b></div>"; break;
        case Line::Item: html += "<div><span style='color:#2b8a3e'>" + QString(QChar(0x2713)) + "</span> " + text + "</div>"; break;
        case Line::More: html += "<div style='color:" + muted + "'><i>" + text + "</i></div>"; break;
        case Line::Footer: {
            QStringList parts;
            if (!value.isEmpty()) parts << "<span style='color:" + QString(colours(Line::Red).ink) + "'>" + value + "</span>";
            if (!text.isEmpty()) parts << text;
            html += QString("<div style='margin-top:8px; font-size:8pt; color:%2'>%1</div>").arg(parts.join(" · "), muted);
            break;
        }
        default: html += "<div style='color:" + muted + "'>" + text + "</div>"; break;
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
QString Recap::summary(const RecapPeriod &p, const TaskRecap &tasks) {
    const auto &d = p.totals;
    if (!agentWork(d) && tasks.isEmpty())
        return p.span == RecapSpan::Week ? Pet::tr("No agent work in the last 7 days.")
             : p.span == RecapSpan::Month ? Pet::tr("No agent work yet this month.") : Pet::tr("No agent work last month.");
    // The headline only: how much and where, and the tasks. The card has the rest.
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
    } else {
        parts << Pet::tr("%1: %2").arg(name, tasks.done() ? tasksDone(tasks.done()) : subtasksDone(tasks.subtasks));
    }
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
