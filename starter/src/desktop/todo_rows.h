#pragma once
#include "todo_panel.h"

// Which task a row of the checklist stands for, so that it is found again in the file as it is now.
namespace pet {
struct Ref {
    QString slug, group, title;
    bool done = false;
    int nth = 0; // Among tasks of the same group, title and state.
};
inline Ref refOf(const QTreeWidgetItem *item) {
    return {item->data(0, TodoTree::SlugRole).toString(), item->data(0, TodoTree::GroupRole).toString(),
            item->data(0, TodoTree::TitleRole).toString(), item->data(0, TodoTree::DoneRole).toBool(),
            item->data(0, TodoTree::NthRole).toInt()};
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
}
