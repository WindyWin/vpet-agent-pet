#include "document.h"
#include <QRegularExpression>

namespace pet::todo {
static const QByteArray byteOrderMark("\xef\xbb\xbf");
static const QChar tick(0x2713);

static const QRegularExpression &taskLine() {
    static const QRegularExpression re("^([-*]) \\[([ xX])\\][ \\t]+(\\S.*?)[ \\t]*$");
    return re;
}
static const QRegularExpression &subtaskLine() {
    static const QRegularExpression re("^([ \\t]+[-*] )\\[([ xX])\\][ \\t]+(\\S.*?)[ \\t]*$");
    return re;
}
static QString clean(const QString &title) {
    static const QRegularExpression breaks("[\\r\\n\\x{2028}\\x{2029}]+");
    return QString(title).replace(breaks, " ").trimmed();
}

// The white space every line with words starts with.
static QString indentOf(const QStringList &lines) {
    static const QRegularExpression leading("^[ \\t]*");
    QString common;
    bool first = true;
    for (const auto &line : lines) {
        if (line.trimmed().isEmpty()) continue;
        const auto indent = leading.match(line).captured();
        if (first) common = indent;
        while (!indent.startsWith(common)) common.chop(1);
        first = false;
    }
    return common;
}
QString Document::tidyNote(const QString &note) {
    static const QRegularExpression breaks("\\r\\n|[\\r\\n\\x{2028}\\x{2029}]");
    auto lines = note.split(breaks);
    while (!lines.isEmpty() && lines.first().trimmed().isEmpty()) lines.removeFirst();
    while (!lines.isEmpty() && lines.last().trimmed().isEmpty()) lines.removeLast();
    const int indent = int(indentOf(lines).size());
    for (auto &line : lines) line = line.trimmed().isEmpty() ? QString() : line.mid(indent);
    return lines.join('\n');
}
Document::Document(const QByteArray &data) {
    bom_ = data.startsWith(byteOrderMark);
    const auto body = bom_ ? data.mid(byteOrderMark.size()) : data;
    for (int from = 0; from < body.size();) {
        const int newline = body.indexOf('\n', from);
        if (newline < 0) { lines_.append({body.mid(from), {}}); break; }
        const bool carriage = newline > from && body.at(newline - 1) == '\r';
        lines_.append({body.mid(from, newline - from - (carriage ? 1 : 0)), carriage ? "\r\n" : "\n"});
        from = newline + 1;
    }
    finalNewline_ = lines_.isEmpty() || !lines_.last().end.isEmpty();
    for (const auto &line : lines_) if (!line.end.isEmpty()) { eol_ = line.end; break; }
    parse();
}
QByteArray Document::bytes() const {
    QByteArray data = bom_ ? byteOrderMark : QByteArray();
    for (const auto &line : lines_) data += line.text + line.end;
    return data;
}
QString Document::text(int line) const { return QString::fromUtf8(lines_.at(line).text); }
bool Document::blank(int line) const { return lines_.at(line).text.trimmed().isEmpty(); }

void Document::parse() {
    static const QRegularExpression fenceLine("^ {0,3}(`{3,}|~{3,})");
    static const QRegularExpression noteFences("^[ \\t]*(`{3,}|~{3,})"); // Indented as the note is.
    static const QRegularExpression heading("^##[ \\t]+(.*?)(?:[ \\t]+#+)?[ \\t]*$");
    static const QRegularExpression ticked(QString("[ \\t]+%1(\\d{4}-\\d{2}-\\d{2})$").arg(tick));
    groups_ = {Group{}};
    int i = 0;
    // Front matter holds no tasks.
    if (!lines_.isEmpty() && lines_.first().text == "---")
        for (int j = 1; j < lines_.size(); ++j)
            if (lines_[j].text == "---" || lines_[j].text == "...") { i = j + 1; break; }
    QString fence; // The fence that opened a code block, whose lines are not tasks.
    for (; i < lines_.size(); ++i) {
        const auto line = text(i);
        if (!fence.isEmpty()) {
            if (line.trimmed().startsWith(fence)) fence.clear();
            continue;
        }
        if (const auto m = fenceLine.match(line); m.hasMatch()) { fence = m.captured(1); continue; }
        if (const auto m = heading.match(line); m.hasMatch()) {
            groups_.append({m.captured(1), i, m.captured(1).compare("Done", Qt::CaseInsensitive) == 0, {}});
            continue;
        }
        const auto m = taskLine().match(line);
        if (!m.hasMatch()) continue;
        Task task;
        task.line = i;
        task.done = m.captured(2) != " ";
        task.text = m.captured(3);
        if (task.done)
            if (const auto date = ticked.match(task.text); date.hasMatch()) {
                task.doneOn = QDate::fromString(date.captured(1), Qt::ISODate);
                if (task.doneOn.isValid()) task.text.truncate(date.capturedStart());
            }
        const auto parts = tokens(task.text);
        task.title = parts.title;
        task.important = parts.important;
        task.due = parts.due;
        // Indented lines under a task are its note; blank ones count only when more of the note follows.
        int end = i + 1;
        for (int j = end; j < lines_.size(); ++j) {
            if (blank(j)) continue;
            if (!lines_[j].text.startsWith(' ') && !lines_[j].text.startsWith('\t')) break;
            end = j + 1;
        }
        task.lines = end - i;
        QStringList note, body;
        QString noteFence; // Subtasks are not looked for in a code block of the note.
        for (int j = i + 1; j < end; ++j) {
            const auto words = text(j);
            body << words;
            if (!noteFence.isEmpty()) {
                if (words.trimmed().startsWith(noteFence)) noteFence.clear();
                note << words;
                continue;
            }
            if (const auto f = noteFences.match(words); f.hasMatch()) { noteFence = f.captured(1); note << words; continue; }
            const auto sub = subtaskLine().match(words);
            if (!sub.hasMatch()) { note << words; continue; }
            Subtask each;
            each.line = j;
            each.done = sub.captured(2) != " ";
            QString title = sub.captured(3);
            if (each.done)
                if (const auto date = ticked.match(title); date.hasMatch()) {
                    each.doneOn = QDate::fromString(date.captured(1), Qt::ISODate);
                    if (each.doneOn.isValid()) title.truncate(date.capturedStart());
                }
            each.title = title;
            task.subtasks.append(each);
        }
        task.note = tidyNote(note.join('\n'));
        task.body = tidyNote(body.join('\n'));
        groups_.last().tasks.append(task);
        i = end - 1;
    }
}
void Document::settle() {
    for (int i = 0; i < lines_.size(); ++i)
        if (lines_[i].end.isEmpty()) lines_[i].end = eol_;
    if (!finalNewline_ && !lines_.isEmpty()) lines_.last().end.clear();
    parse();
}
int Document::openCount() const {
    int count = 0;
    for (const auto &group : groups_)
        for (const auto &task : group.tasks) count += !task.done;
    return count;
}
bool Document::find(int line, int &group, int &index) const {
    for (group = 0; group < groups_.size(); ++group)
        for (index = 0; index < groups_[group].tasks.size(); ++index)
            if (groups_[group].tasks[index].line == line) return true;
    return false;
}
int Document::firstGroup() const {
    if (!groups_.first().tasks.isEmpty()) return 0;
    for (int i = 1; i < groups_.size(); ++i)
        if (!groups_[i].done) return i;
    return 0;
}
int Document::groupEnd(int group) const {
    const auto &g = groups_.at(group);
    if (!g.tasks.isEmpty()) return g.tasks.last().line + g.tasks.last().lines;
    if (g.heading >= 0) return g.heading + 1;
    return groups_.size() > 1 ? groups_[1].heading : int(lines_.size());
}
void Document::insert(int at, const QVector<Line> &block) {
    for (int i = 0; i < block.size(); ++i) lines_.insert(at + i, block[i]);
}
// At the end of a group. Above the first heading of a file with no tasks there, a blank line keeps them apart.
void Document::addBlock(int group, const QVector<Line> &block) {
    const auto &g = groups_.at(group);
    const bool beforeHeading = g.heading < 0 && g.tasks.isEmpty() && groups_.size() > 1;
    const int at = groupEnd(group);
    insert(at, block);
    if (beforeHeading) lines_.insert(at + block.size(), made({}));
    settle();
}
QVector<Document::Line> Document::take(int line, int lines) {
    const auto block = lines_.mid(line, lines);
    lines_.remove(line, lines);
    return block;
}
void Document::mark(QByteArray &line, const QString &text, bool done, QDate doneOn) const {
    QString made = QString(line.startsWith('*') ? "*" : "-") + (done ? " [x] " : " [ ] ") + text;
    if (done && doneOn.isValid()) made += QString(" ") + tick + doneOn.toString(Qt::ISODate);
    line = made.toUtf8();
}
bool Document::add(const QString &text, const QString &note, const QString &into) {
    const auto name = canonical(clean(text));
    if (name.isEmpty()) return false;
    QVector<Line> block{made(("- [ ] " + name).toUtf8())};
    if (const auto tidy = tidyNote(note); !tidy.isEmpty())
        for (const auto &words : tidy.split('\n')) block.append(made(words.isEmpty() ? QByteArray() : ("  " + words).toUtf8()));
    int group = firstGroup();
    for (int i = 1; !into.isEmpty() && i < groups_.size(); ++i)
        if (!groups_[i].done && groups_[i].name.compare(into, Qt::CaseInsensitive) == 0) { group = i; break; }
    addBlock(group, block);
    return true;
}
bool Document::rename(int line, const QString &text) {
    int group, index;
    const auto name = canonical(clean(text));
    if (name.isEmpty() || !find(line, group, index)) return false;
    const auto task = groups_[group].tasks[index];
    if (canonical(task.text) == name) return false;
    mark(lines_[line].text, name, task.done, task.doneOn);
    settle();
    return true;
}
bool Document::setDue(int line, const Due &due) {
    int group, index;
    if (!find(line, group, index)) return false;
    const auto task = groups_[group].tasks[index];
    if (task.due == due) return false;
    auto parts = tokens(task.text);
    // An earlier date of the line stays text until the last one goes; taking the date off takes those too.
    while (!due.isValid() && parts.due.isValid()) {
        const auto next = tokens(parts.title);
        if (!next.due.isValid()) break;
        parts.title = next.title;
        parts.important = parts.important || next.important;
    }
    mark(lines_[line].text, parts.title + (parts.important ? " !" : "") + (due.isValid() ? " " + due.token() : QString()),
         task.done, task.doneOn);
    settle();
    return true;
}
bool Document::setImportant(int line, bool important) {
    int group, index;
    if (!find(line, group, index)) return false;
    const auto task = groups_[group].tasks[index];
    if (task.important == important) return false;
    const auto parts = tokens(task.text);
    mark(lines_[line].text, parts.title + (important ? " !" : "") + (parts.due.isValid() ? " " + parts.due.token() : QString()),
         task.done, task.doneOn);
    settle();
    return true;
}
bool Document::setNote(int line, const QString &note) {
    int group, index;
    if (!find(line, group, index)) return false;
    const auto task = groups_[group].tasks[index];
    const auto tidy = tidyNote(note);
    if (tidy == task.body) return false;
    QStringList old;
    for (int i = line + 1; i < line + task.lines; ++i) old << text(i);
    auto indent = indentOf(old);
    if (indent.isEmpty()) indent = "  ";
    take(line + 1, task.lines - 1);
    QVector<Line> block;
    if (!tidy.isEmpty())
        for (const auto &words : tidy.split('\n')) block.append(made(words.isEmpty() ? QByteArray() : (indent + words).toUtf8()));
    insert(line + 1, block);
    settle();
    return true;
}
bool Document::findSub(int subLine, int &group, int &index, int &sub) const {
    for (group = 0; group < groups_.size(); ++group)
        for (index = 0; index < groups_[group].tasks.size(); ++index)
            for (sub = 0; sub < groups_[group].tasks[index].subtasks.size(); ++sub)
                if (groups_[group].tasks[index].subtasks[sub].line == subLine) return true;
    return false;
}
// Rewrites a subtask's line with its box, words and tick date; its indent and bullet stay.
bool Document::markSub(int subLine, const QString &words, bool done, QDate doneOn) {
    const auto match = subtaskLine().match(text(subLine));
    if (!match.hasMatch()) return false;
    QString made = match.captured(1) + (done ? "[x] " : "[ ] ") + words;
    if (done && doneOn.isValid()) made += QString(" ") + tick + doneOn.toString(Qt::ISODate);
    lines_[subLine].text = made.toUtf8();
    return true;
}
bool Document::addSubtask(int line, const QString &title) {
    int group, index;
    const auto words = clean(title);
    if (words.isEmpty() || !find(line, group, index)) return false;
    const auto task = groups_[group].tasks[index];
    QString indent;
    if (!task.subtasks.isEmpty()) indent = subtaskLine().match(text(task.subtasks.first().line)).captured(1);
    else {
        QStringList old;
        for (int i = line + 1; i < line + task.lines; ++i) old << text(i);
        indent = indentOf(old);
        if (indent.isEmpty()) indent = "  ";
        indent += "- ";
    }
    insert(line + task.lines, {made((indent + "[ ] " + words).toUtf8())});
    settle();
    return true;
}
bool Document::setSubtaskDone(int subLine, bool done, QDate today) {
    int group, index, sub;
    if (!findSub(subLine, group, index, sub)) return false;
    const auto &each = groups_[group].tasks[index].subtasks[sub];
    if (each.done == done || !markSub(subLine, each.title, done, done ? today : QDate())) return false;
    settle();
    return true;
}
bool Document::renameSubtask(int subLine, const QString &title) {
    int group, index, sub;
    const auto words = clean(title);
    if (words.isEmpty() || !findSub(subLine, group, index, sub)) return false;
    const auto &each = groups_[group].tasks[index].subtasks[sub];
    if (each.title == words || !markSub(subLine, words, each.done, each.doneOn)) return false;
    settle();
    return true;
}
bool Document::removeSubtask(int subLine) {
    int group, index, sub;
    if (!findSub(subLine, group, index, sub)) return false;
    take(subLine, 1);
    settle();
    return true;
}
bool Document::expand(const QDateTime &now, const std::function<bool(int)> &which) {
    bool changed = false;
    for (const auto &group : std::as_const(groups_))
        for (const auto &task : group.tasks) {
            if (task.done || !which(task.line)) continue;
            const auto expanded = expandShorthands(task.text, now);
            if (expanded == task.text) continue;
            auto &line = lines_[task.line].text;
            line.replace(line.lastIndexOf(task.text.toUtf8()), task.text.toUtf8().size(), expanded.toUtf8());
            changed = true;
        }
    if (changed) settle();
    return changed;
}
int Document::groupNamed(const QString &name) {
    for (int i = name.isEmpty() ? 0 : 1; i < groups_.size(); ++i)
        if (groups_[i].name.compare(name, Qt::CaseInsensitive) == 0) return i;
    // Done stays last: a new group goes before it.
    int at = lines_.size();
    if (name.compare("Done", Qt::CaseInsensitive) != 0)
        for (const auto &group : groups_) if (group.done) { at = group.heading; break; }
    QVector<Line> block;
    if (at == lines_.size()) {
        if (at > 0 && !blank(at - 1)) block.append(made({}));
        block.append(made(("## " + name).toUtf8()));
    } else {
        block = {made(("## " + name).toUtf8()), made({})};
    }
    insert(at, block);
    settle();
    return groupNamed(name);
}
bool Document::setDone(int line, bool done, QDate today) {
    int group, index;
    if (!find(line, group, index)) return false;
    const auto task = groups_[group].tasks[index];
    if (task.done == done) return false;
    const bool wasInDone = groups_[group].done;
    mark(lines_[line].text, task.text, done, done ? today : QDate());
    if (done ? wasInDone : !wasInDone) { settle(); return true; } // Already where it belongs.
    const auto block = take(line, task.lines);
    settle();
    addBlock(done ? groupNamed("Done") : firstGroup(), block);
    return true;
}
bool Document::remove(int line) {
    int group, index;
    if (!find(line, group, index)) return false;
    take(line, groups_[group].tasks[index].lines);
    settle();
    return true;
}
bool Document::move(int line, int group, int before, QDate today) {
    int from, index;
    if (group < 0 || group >= groups_.size() || !find(line, from, index)) return false;
    const auto task = groups_[from].tasks[index];
    const auto &target = groups_[group];
    const bool done = target.done ? true : groups_[from].done ? false : task.done;
    int at = before >= 0 && before < target.tasks.size() ? target.tasks[before].line : groupEnd(group);
    const bool onItself = from == group && (at == line || at == line + task.lines);
    if (onItself) return false;
    const bool beforeHeading = target.heading < 0 && target.tasks.isEmpty() && groups_.size() > 1;
    if (done != task.done) mark(lines_[line].text, task.text, done, done ? today : QDate());
    const auto block = take(line, task.lines);
    if (at > line) at -= task.lines;
    insert(at, block);
    if (beforeHeading) lines_.insert(at + block.size(), made({}));
    settle();
    return true;
}
QByteArray Document::takeDone() {
    static const QRegularExpression higher("^#{1,2}[ \\t]");
    QByteArray taken;
    for (bool found = true; found;) {
        found = false;
        for (const auto &group : std::as_const(groups_)) {
            if (!group.done) continue;
            int start = group.heading, end = start + 1;
            while (end < lines_.size() && !higher.match(text(end)).hasMatch()) ++end;
            for (int i = start; i < end; ++i) taken += lines_[i].text + eol_;
            // The blank line that set the section apart goes with it.
            if (end == lines_.size() && start > 0 && blank(start - 1)) --start;
            lines_.remove(start, end - start);
            settle();
            found = true;
            break;
        }
    }
    return taken;
}
void Document::merge(const Document &other) {
    for (const auto &group : other.groups_) {
        for (const auto &task : group.tasks) {
            QVector<Line> block = other.lines_.mid(task.line, task.lines);
            for (auto &line : block) line.end = eol_;
            const int target = group.name.isEmpty() ? firstGroup() : groupNamed(group.name);
            addBlock(target, block);
        }
    }
}
}
