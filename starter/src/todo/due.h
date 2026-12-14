#pragma once
#include <QDateTime>
#include <QString>

// The two tokens a task line may carry (docs/adr/0066-todo-lists.md): `!` for important and `@YYYY-MM-DD[ HH:MM]`
// for a due date in local time, each a word on its own. Shorthands such as `@2d` are made into dates when the user
// enters them, so a file never holds a relative one.
namespace pet::todo {
struct Due {
    QDate date;
    QTime time; // Invalid for a date alone; such a task never rings.
    bool isValid() const { return date.isValid(); }
    bool timed() const { return date.isValid() && time.isValid(); }
    QDateTime moment() const { return timed() ? QDateTime(date, time) : QDateTime(); }
    // A date alone is late the day after; a time is late from that minute on.
    bool overdue(const QDateTime &now) const { return isValid() && (timed() ? moment() <= now : date < now.date()); }
    QString token() const; // "@2026-12-13 15:00"; empty when invalid.
    bool operator==(const Due &other) const { return date == other.date && time == other.time; }
};
struct Tokens {
    QString title; // The text without its tokens.
    bool important = false;
    Due due; // The last valid date of the line; earlier ones stay text.
};
// A line that is nothing but tokens is all title.
Tokens tokens(const QString &text);
// The text with its tokens at the end, as the app writes a task.
QString canonical(const QString &text);
// `@30m`, `@2d`, `@fri 15:00`, `@mai` and the like, replaced where they stand. Anything else is left alone.
QString expandShorthands(const QString &text, const QDateTime &now);
}
