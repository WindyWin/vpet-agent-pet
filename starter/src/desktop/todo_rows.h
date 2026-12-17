#pragma once
#include "todo_panel.h"

// Which task a row of the checklist stands for, so that it is found again in the file as it is now.
namespace pet {
struct Ref {
    QString slug, group, title;
    bool done = false;
    int nth = 0; // Among tasks of the same group, title and state.
    int sub = -1; // For a subtask's row: which of the task's subtasks it is; -1 for a task's row.
};
inline Ref refOf(const QTreeWidgetItem *item) {
    return {item->data(0, TodoTree::SlugRole).toString(), item->data(0, TodoTree::GroupRole).toString(),
            item->data(0, TodoTree::TitleRole).toString(), item->data(0, TodoTree::DoneRole).toBool(),
            item->data(0, TodoTree::NthRole).toInt(),
            item->data(0, TodoTree::KindRole).toInt() == TodoTree::Subtask ? item->data(0, TodoTree::SubRole).toInt() : -1};
}
// The task's line, or -1 when it is no longer there.
inline int locate(const todo::Document &document, const Ref &ref) {
    int seen = 0;
    for (const auto &group : document.groups()) {
        if (group.name != ref.group) continue;
        for (const auto &task : group.tasks)
            if (task.title == ref.title && task.done == ref.done && seen++ == ref.nth) return task.line;
    }
    return -1;
}
// The line of the subtask a row stands for, or -1 when its task or the subtask with these words is no longer there.
inline int locateSub(const todo::Document &document, const Ref &ref, const QString &words) {
    const int line = locate(document, ref);
    if (line < 0 || ref.sub < 0) return -1;
    for (const auto &group : document.groups())
        for (const auto &task : group.tasks)
            if (task.line == line && ref.sub < task.subtasks.size() && task.subtasks[ref.sub].title == words)
                return task.subtasks[ref.sub].line;
    return -1;
}
}
