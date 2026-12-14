#include "due.h"
#include <QHash>
#include <QRegularExpression>
#include <QVector>

namespace pet::todo {
namespace {
struct Span { int from = 0, length = 0; };
// A span with the blanks before it, so that taking a token out leaves no double space.
Span widened(const QString &text, Span span) {
    while (span.from > 0 && (text.at(span.from - 1) == ' ' || text.at(span.from - 1) == '\t')) { --span.from; ++span.length; }
    return span;
}
// "15:00", "9am", "9:30pm"; invalid for anything else.
QTime timeOfDay(const QString &word) {
    static const QRegularExpression re("^(\\d{1,2})(?::(\\d{2}))?(am|pm)?$", QRegularExpression::CaseInsensitiveOption);
    const auto m = re.match(word);
    if (!m.hasMatch() || (m.captured(2).isEmpty() && m.captured(3).isEmpty())) return {};
    int hour = m.captured(1).toInt();
    const auto half = m.captured(3).toLower();
    if (!half.isEmpty()) {
        if (hour < 1 || hour > 12) return {};
        hour = hour % 12 + (half == "pm" ? 12 : 0);
    }
    return QTime(hour, m.captured(2).toInt()); // Invalid out of range.
}
// The day a word names, seen from `today`; invalid for a word that names none.
QDate namedDay(const QString &word, QDate today) {
    static const QHash<QString, int> weekdays{{"mon", 1}, {"tue", 2}, {"wed", 3}, {"thu", 4}, {"fri", 5}, {"sat", 6}, {"sun", 7},
                                              {"t2", 1}, {"t3", 2}, {"t4", 3}, {"t5", 4}, {"t6", 5}, {"t7", 6}, {"cn", 7}};
    if (word == "today" || word == "nay") return today;
    if (word == "tomorrow" || word == "tmr" || word == "mai") return today.addDays(1);
    // The next such day; on that day itself, a week later.
    if (const int day = weekdays.value(word)) return today.addDays((day - today.dayOfWeek() + 6) % 7 + 1);
    static const QRegularExpression count("^(\\d{1,4})(d|w|ng|tuan)$");
    if (const auto m = count.match(word); m.hasMatch())
        return today.addDays(m.captured(1).toInt() * (m.captured(2) == "w" || m.captured(2) == "tuan" ? 7 : 1));
    return {};
}
// "30m", "2h", "1h30m", and the Vietnamese "p" and "g", in minutes; 0 for anything else.
qint64 duration(const QString &word) {
    static const QRegularExpression re("^(?:(\\d{1,4})(?:hours|hour|h|g))?(?:(\\d{1,4})(?:minutes|minute|mins|min|m|p))?$");
    const auto m = re.match(word);
    return m.hasMatch() ? m.captured(1).toLongLong() * 60 + m.captured(2).toLongLong() : 0;
}
}

QString Due::token() const {
    if (!isValid()) return {};
    return "@" + date.toString("yyyy-MM-dd") + (time.isValid() ? " " + time.toString("HH:mm") : QString());
}

Tokens tokens(const QString &text) {
    static const QRegularExpression re("(?<!\\S)(?:(!)|@(\\d{4}-\\d{2}-\\d{2})(?:[ \\t]+(\\d{1,2}:\\d{2})(?!\\S))?)(?!\\S)");
    Tokens found;
    QVector<Span> spans;
    Span dated;
    for (auto it = re.globalMatch(text); it.hasNext();) {
        const auto m = it.next();
        if (!m.captured(1).isEmpty()) {
            found.important = true;
            spans.append({int(m.capturedStart()), 1});
            continue;
        }
        const auto date = QDate::fromString(m.captured(2), Qt::ISODate);
        if (!date.isValid()) continue;
        const auto time = m.captured(3).isEmpty() ? QTime() : QTime::fromString(m.captured(3), "H:mm");
        found.due = {date, time};
        // An impossible time stays in the title.
        const auto end = time.isValid() ? m.capturedEnd(3) : m.capturedEnd(2);
        dated = {int(m.capturedStart()), int(end - m.capturedStart())};
    }
    if (dated.length) spans.append(dated);
    std::sort(spans.begin(), spans.end(), [](const Span &a, const Span &b) { return a.from > b.from; });
    QString title = text;
    for (const auto &span : std::as_const(spans)) {
        const auto whole = widened(title, span);
        title.remove(whole.from, whole.length);
    }
    title = title.trimmed();
    if (title.isEmpty()) return {text.trimmed(), false, {}};
    found.title = title;
    return found;
}

QString canonical(const QString &text) {
    const auto parts = tokens(text);
    return parts.title + (parts.important ? " !" : "") + (parts.due.isValid() ? " " + parts.due.token() : QString());
}

QString expandShorthands(const QString &text, const QDateTime &now) {
    static const QRegularExpression word("(?<!\\S)@(\\S+)");
    static const QRegularExpression following("[ \\t]+(\\d{1,2}(?::\\d{2})?(?:am|pm)?)(?!\\S)",
                                              QRegularExpression::CaseInsensitiveOption);
    QString result;
    qsizetype copied = 0;
    for (auto it = word.globalMatch(text); it.hasNext();) {
        const auto m = it.next();
        if (m.capturedStart() < copied) continue;
        const auto name = m.captured(1).toLower();
        qsizetype end = m.capturedEnd();
        Due due;
        if (const auto minutes = duration(name)) {
            const auto then = now.addSecs(minutes * 60);
            due = {then.date(), QTime(then.time().hour(), then.time().minute())};
        } else if (const auto date = namedDay(name, now.date()); date.isValid()) {
            due.date = date;
            const auto after = following.match(text, end, QRegularExpression::NormalMatch,
                                               QRegularExpression::AnchorAtOffsetMatchOption);
            if (after.hasMatch())
                if (const auto time = timeOfDay(after.captured(1)); time.isValid()) { due.time = time; end = after.capturedEnd(); }
        } else if (const auto time = timeOfDay(name); time.isValid()) {
            // Today, or tomorrow once it has passed.
            due = {time > now.time() ? now.date() : now.date().addDays(1), time};
        }
        if (!due.isValid() || due.date.year() > 9999) continue;
        result += QStringView(text).mid(copied, m.capturedStart() - copied);
        result += due.token();
        copied = end;
    }
    return result + text.mid(copied);
}
}
