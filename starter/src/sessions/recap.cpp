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
            auto &d = at(date);
            d.longWaits += waited >= longWaitMs; d.longestWaitMs = std::max(d.longestWaitMs, waited);
            changed = true;
        }
    }
    if (!s) return changed;
    // Questions for the user ("input") are not approvals.
    if (e.kind == "attention" && e.reason != "input" && !waiting_.contains(k)) {
        if (waiting_.size() >= Sessions::maxSessions)
            waiting_.erase(std::min_element(waiting_.begin(), waiting_.end()));
        waiting_[k] = e.timestamp; ++at(date).approvals;
        return true;
    }
    if (failure(e, s)) { ++at(date).errors; return true; }
    if (e.kind == "turn_finished" && !e.waiting) {
        auto &d = at(date);
        ++d.turns; d.longestTurnMs = std::max(d.longestTurnMs, s->lastTurnMs);
        const auto project = projectFolder(s->project);
        if (d.projects.contains(project) || d.projects.size() < maxProjects) ++d.projects[project];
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
static bool agentWork(const RecapDay &d) { return d.turns || d.errors || d.approvals; }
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
// One line of the breakdown. `value` is what a card puts in the column at the right.
struct Line {
    enum Kind { Title, Row, Note, Section, Item, More } kind;
    QString text, value;
};
QVector<Line> lines(const RecapDay &d, const TaskRecap &tasks) {
    QVector<Line> out{{Line::Title, Pet::tr("Today's recap"), {}}};
    QVector<QPair<QString, int>> projects;
    for (auto it = d.projects.begin(); it != d.projects.end(); ++it) projects.append({it.key(), it.value()});
    std::stable_sort(projects.begin(), projects.end(), [](const auto &a, const auto &b) { return a.second > b.second; });
    for (int i = 0; i < projects.size() && i < Recap::shownProjects; ++i)
        out.append({Line::Row, shown(projects[i].first), turns(projects[i].second)});
    if (projects.size() > Recap::shownProjects) {
        int rest = 0;
        for (int i = Recap::shownProjects; i < projects.size(); ++i) rest += projects[i].second;
        out.append({Line::More, Pet::tr("and %1 more projects").arg(projects.size() - Recap::shownProjects), turns(rest)});
    }
    if (projects.isEmpty() && tasks.isEmpty()) out.append({Line::Note, Pet::tr("No finished turns yet."), {}});
    QStringList totals;
    if (d.errors) totals << errors(d.errors);
    //: %1 = "2 approvals", %2 = a duration such as "12 min"
    if (d.approvals) totals << (d.longestWaitMs >= 60000 ? Pet::tr("%1, longest wait %2").arg(approvals(d.approvals), duration(d.longestWaitMs))
                                                         : approvals(d.approvals));
    if (d.longestTurnMs >= 60000) totals << Pet::tr("longest run %1").arg(duration(d.longestTurnMs));
    if (!totals.isEmpty()) out.append({Line::Note, totals.join(" · "), {}});
    if (!tasks.isEmpty()) {
        out.append({Line::Section, tasks.done() ? tasksDone(tasks.done()) : subtasksDone(tasks.subtasks), {}});
        const int shownCount = qMin(int(tasks.titles.size()), Recap::shownTasks);
        for (int i = 0; i < shownCount; ++i) out.append({Line::Item, shortTitle(tasks.titles[i]), {}});
        if (shownCount && tasks.done() > shownCount) out.append({Line::More, Pet::tr("and %1 more tasks").arg(tasks.done() - shownCount), {}});
        if (tasks.done() && tasks.subtasks) out.append({Line::Note, subtasksDone(tasks.subtasks), {}});
    }
    return out;
}
}
QString Recap::breakdown(const RecapDay &d, const TaskRecap &tasks) {
    QStringList out;
    for (const auto &line : lines(d, tasks)) {
        if (line.kind == Line::Item) out << QString(QChar(0x2713)) + " " + line.text;
        else out << (line.value.isEmpty() ? line.text : line.text + " · " + line.value);
    }
    return out.join('\n');
}
QString Recap::breakdownHtml(const RecapDay &d, const TaskRecap &tasks) {
    const auto all = lines(d, tasks);
    QString html;
    bool table = false;
    const auto closeTable = [&] { if (table) html += "</table>"; table = false; };
    for (const auto &line : all) {
        const auto text = line.text.toHtmlEscaped(), value = line.value.toHtmlEscaped();
        if (line.kind == Line::Row || (line.kind == Line::More && !line.value.isEmpty())) {
            if (!table) html += "<table width='100%' cellspacing='0' cellpadding='1'>";
            table = true;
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
QJsonObject Recap::toJson() const {
    QJsonArray days;
    for (const auto &d : days_) {
        QJsonObject projects;
        for (auto it = d.projects.begin(); it != d.projects.end(); ++it) projects[it.key()] = it.value();
        days.append(QJsonObject{{"date", d.date.toString(Qt::ISODate)}, {"turns", d.turns}, {"errors", d.errors},
                                {"approvals", d.approvals}, {"long_waits", d.longWaits},
                                {"longest_turn_ms", double(d.longestTurnMs)}, {"longest_wait_ms", double(d.longestWaitMs)},
                                {"projects", projects}});
    }
    return {{"version", 1}, {"days", days}};
}
bool Recap::fromJson(const QJsonObject &object, Recap &recap) {
    auto count = [](const QJsonValue &value, double high, qint64 &out) {
        const double n = value.toDouble(-1);
        if (!value.isDouble() || !std::isfinite(n) || n != std::floor(n) || n < 0 || n > high) return false;
        out = qint64(n); return true;
    };
    if (object["version"].toInt() != 1 || !object["days"].isArray()) return false;
    const auto days = object["days"].toArray();
    if (days.size() > keepDays) return false;
    Recap result;
    for (const auto &value : days) {
        const auto o = value.toObject();
        RecapDay d; d.date = QDate::fromString(o["date"].toString(), Qt::ISODate);
        qint64 turns, errors, approvals, longWaits;
        if (!value.isObject() || !d.date.isValid() || !o["projects"].isObject() ||
            (!result.days_.isEmpty() && d.date <= result.days_.last().date) ||
            !count(o["turns"], 2147483647, turns) || !count(o["errors"], 2147483647, errors) ||
            !count(o["approvals"], 2147483647, approvals) || !count(o["long_waits"], 2147483647, longWaits) ||
            !count(o["longest_turn_ms"], 9007199254740991.0, d.longestTurnMs) ||
            !count(o["longest_wait_ms"], 9007199254740991.0, d.longestWaitMs))
            return false;
        d.turns = int(turns); d.errors = int(errors); d.approvals = int(approvals); d.longWaits = int(longWaits);
        const auto projects = o["projects"].toObject();
        if (projects.size() > maxProjects) return false;
        for (auto it = projects.begin(); it != projects.end(); ++it) {
            qint64 n;
            if (it.key().isEmpty() || it.key().size() > 256 || !count(it.value(), 2147483647, n)) return false;
            d.projects[it.key()] = int(n);
        }
        result.days_.append(d);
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
