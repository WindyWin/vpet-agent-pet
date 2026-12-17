#pragma once
#include "due.h"
#include <QByteArray>
#include <QDate>
#include <QString>
#include <QVector>
#include <functional>

// A todo list as a Markdown file (docs/adr/0066-todo-lists.md). The file is the only stored copy of the tasks, so
// the model keeps every line: an edit rewrites only the lines of the task it touches, and everything the parser
// does not understand stays byte for byte, in place.
namespace pet::todo {
// An indented task-list line under a task: `  - [ ] write the tests`. It is a checkbox and words, no more: a `!` or an
// `@` in it stays text. One level only: a deeper line is listed here too, with its own indent kept.
struct Subtask {
    int line = 0;  // Its own line; how edits name it.
    QString title; // Its words, without the tick date.
    bool done = false;
    QDate doneOn;
};
struct Task {
    int line = 0;  // Index of the task's own line; how edits name a task.
    int lines = 1; // With the indented lines under it (its note and subtasks), which move with it.
    QString title; // Without its tokens.
    QString text;  // With them, as the line has it.
    bool important = false;
    Due due;
    QString note; // The indented lines under it that are not subtasks, without their indent: what a row previews.
    QString body; // Every indented line under it, subtasks included: what the note page edits and a move carries.
    QVector<Subtask> subtasks;
    bool done = false;
    QDate doneOn;
    int subtasksDone() const {
        int count = 0;
        for (const auto &sub : subtasks) count += sub.done;
        return count;
    }
};
struct Group {
    QString name;     // The `##` heading; empty for tasks above the first one.
    int heading = -1; // Its line; -1 for the unnamed group.
    bool done = false; // `## Done`.
    QVector<Task> tasks;
};
class Document {
public:
    Document() : Document(QByteArray()) {}
    explicit Document(const QByteArray &data);
    QByteArray bytes() const;
    // The unnamed group first (it may be empty), then one per `##` heading.
    const QVector<Group> &groups() const { return groups_; }
    int openCount() const;
    // Adds an open task to the first group that is not Done, its tokens at the end and `note` under it. False for
    // an empty one.
    // `into` names a group to use instead, where the file has one that is not Done.
    bool add(const QString &title, const QString &note = {}, const QString &into = {});
    bool rename(int line, const QString &text);
    // Sets the task's `@` date and time, or takes every date off it for an invalid `due`.
    bool setDue(int line, const Due &due);
    bool setImportant(int line, bool important); // The `!`.
    // Replaces every line under the task (note and subtasks), indented as they were. False when they would not
    // change.
    bool setNote(int line, const QString &note);
    // Subtasks are named by their own line, as `Subtask::line` has it. Adding one puts it after the task's last
    // line; false for empty words or a task that is not there.
    bool addSubtask(int line, const QString &title);
    bool setSubtaskDone(int subLine, bool done, QDate today);
    bool renameSubtask(int subLine, const QString &text);
    bool removeSubtask(int subLine);
    // A note as a task would keep it: no blank lines at either end, no indent common to all of it.
    static QString tidyNote(const QString &note);
    // Makes the shorthands of the open tasks `which` picks into dates, where they stand. True when any changed.
    bool expand(const QDateTime &now, const std::function<bool(int line)> &which);
    QByteArray lineText(int line) const { return lines_.value(line).text; }
    int lineCount() const { return int(lines_.size()); }
    // Ticking moves the task to the end of `## Done`, made on first use, and dates it; unticking moves it back
    // to the first group. A box ticked outside Done is only unticked where it is.
    bool setDone(int line, bool done, QDate today);
    bool remove(int line);
    // Into `group` (an index into groups()), before its `before`th task, or at its end for -1. Moving into or
    // out of Done ticks or unticks.
    bool move(int line, int group, int before, QDate today);
    // Removes the Done sections and returns them as they were; empty when there is none.
    QByteArray takeDone();
    // Appends the other list's tasks, with their notes, to the groups of the same names.
    void merge(const Document &other);

private:
    struct Line { QByteArray text, end; };
    QString text(int line) const;
    bool blank(int line) const;
    bool find(int line, int &group, int &index) const;
    bool findSub(int subLine, int &group, int &index, int &sub) const;
    bool markSub(int subLine, const QString &text, bool done, QDate doneOn);
    int firstGroup() const;
    int groupEnd(int group) const;
    int groupNamed(const QString &name); // Makes the heading when there is none.
    Line made(const QByteArray &text) const { return {text, eol_}; }
    void insert(int at, const QVector<Line> &block);
    void addBlock(int group, const QVector<Line> &block);
    QVector<Line> take(int line, int lines);
    void mark(QByteArray &line, const QString &text, bool done, QDate doneOn) const;
    void settle(); // Line endings, then parse again.
    void parse();
    QVector<Line> lines_;
    QVector<Group> groups_;
    QByteArray eol_ = "\n";
    bool bom_ = false, finalNewline_ = true;
};
}
