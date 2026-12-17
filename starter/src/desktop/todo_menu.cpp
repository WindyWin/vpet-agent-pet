// A task row's menu (docs/adr/0068-todo-overview.md): due date, importance, group and the rest, on both pages.
#include "todo_rows.h"
#include <QCalendarWidget>
#include <QMenu>
#include <QWidgetAction>

namespace pet {
void TodoPanel::taskMenu(QTreeWidgetItem *item, const QPoint &where) {
    if (!item || item->data(0, TodoTree::HeaderRole).toBool()) return;
    tree_->setCurrentItem(item);
    if (item->data(0, TodoTree::KindRole).toInt() == TodoTree::Subtask) {
        // A subtask has little to offer: the files may change meanwhile, so it is found again by its place.
        const auto sub = refOf(item);
        if (sub.sub < 0) return;
        const auto words = item->data(0, TodoTree::TextRole).toString();
        QMenu small(this);
        small.setObjectName("todoSubtaskMenu");
        bool removing = false;
        auto *remove = small.addAction(tr("Delete subtask"));
        remove->setObjectName("todoDeleteSubtask");
        connect(remove, &QAction::triggered, this, [&removing] { removing = true; });
        small.exec(where);
        if (!removing) return;
        todo::Undo undo;
        if (!store_.edit(sub.slug, [&](todo::Document &document) {
                const int line = locateSub(document, sub, words);
                return line >= 0 && document.removeSubtask(line);
            }, &undo)) { report(tr("Could not change the task.")); return; }
        remember(undo, tr("Subtask deleted"));
        refresh();
        emit changed();
        return;
    }
    // The files may change while the menu is up and rebuild the rows, so the task is named, not the row.
    const auto ref = refOf(item);
    const auto document = store_.load(ref.slug);
    const int line = locate(document, ref);
    const todo::Task *task = nullptr;
    for (const auto &group : document.groups())
        for (const auto &each : group.tasks)
            if (each.line == line) task = &each;
    if (!task) { report(tr("Could not change the task.")); return; }
    const auto time = now();
    const auto today = time.date();
    const auto due = task->due;

    QMenu menu(this);
    menu.setObjectName("todoRowMenu");
    const auto named = [](QAction *action, const char *name) { action->setObjectName(name); return action; };
    std::optional<QDate> day; // An invalid date takes the due date off.
    QString group, list;
    bool moving = false, important = task->important, marking = false, opening = false, removing = false, subtask = false;
    if (!ref.done) {
        connect(named(menu.addAction(tr("Add subtask")), "todoAddSubtask"), &QAction::triggered, this, [&subtask] { subtask = true; });
        menu.addSeparator();
        auto *dates = menu.addMenu(tr("Due"));
        const auto preset = [&](const QString &text, const char *name, QDate date) {
            connect(named(dates->addAction(text), name), &QAction::triggered, this, [&day, date] { day = date; });
        };
        preset(tr("Today"), "todoDueToday", today);
        preset(tr("Tomorrow"), "todoDueTomorrow", today.addDays(1));
        preset(tr("Next week"), "todoDueWeek", today.addDays(7));
        auto *other = dates->addMenu(tr("Pick a date…"));
        auto *calendar = new QCalendarWidget;
        calendar->setObjectName("todoDueCalendar");
        calendar->setGridVisible(false);
        calendar->setVerticalHeaderFormat(QCalendarWidget::NoVerticalHeader);
        calendar->setSelectedDate(due.isValid() ? due.date : today);
        auto *holder = new QWidgetAction(other);
        holder->setDefaultWidget(calendar);
        other->addAction(holder);
        connect(calendar, &QCalendarWidget::clicked, &menu, [&day, &menu](QDate date) { day = date; menu.close(); });
        dates->addSeparator();
        auto *none = named(dates->addAction(tr("Remove due date")), "todoDueNone");
        none->setEnabled(due.isValid());
        connect(none, &QAction::triggered, this, [&day] { day = QDate(); });
        auto *mark = named(menu.addAction(tr("Important")), "todoImportant");
        mark->setCheckable(true);
        mark->setChecked(task->important);
        connect(mark, &QAction::triggered, this, [&](bool on) { important = on; marking = true; });
        auto *groups = menu.addMenu(tr("Move to group"));
        for (const auto &each : document.groups()) {
            // The tasks above the first heading are a group only while there are some.
            if (each.done || each.name == ref.group || (each.name.isEmpty() && each.tasks.isEmpty())) continue;
            const auto label = each.name.isEmpty() ? tr("Top of the list") : QString(each.name).replace('&', "&&");
            connect(named(groups->addAction(label), "todoGroup"), &QAction::triggered, this,
                    [&, name = each.name] { group = name; moving = true; });
        }
        groups->setEnabled(!groups->isEmpty());
        auto *lists = menu.addMenu(tr("Move to list"));
        auto others = sortedLists();
        others.append({todo::Store::inbox, {}, {}, {}});
        for (const auto &each : std::as_const(others)) {
            if (each.slug == ref.slug) continue;
            connect(named(lists->addAction(nameOf(each.slug).replace('&', "&&")), "todoList"), &QAction::triggered, this,
                    [&list, slug = each.slug] { list = slug; });
            lists->actions().last()->setData(each.slug);
        }
        lists->setEnabled(!lists->isEmpty());
    }
    if (overview_) connect(named(menu.addAction(tr("Open list")), "todoOpenList"), &QAction::triggered, this,
                           [&opening] { opening = true; });
    menu.addSeparator();
    connect(named(menu.addAction(tr("Delete")), "todoDelete"), &QAction::triggered, this, [&removing] { removing = true; });
    menu.exec(where);

    if (opening) {
        if (!showList(ref.slug)) return;
        present();
        for (auto *row : openRows()) {
            const auto at = refOf(row);
            if (at.group != ref.group || at.title != ref.title || at.nth != ref.nth) continue;
            tree_->setCurrentItem(row);
            tree_->scrollToItem(row);
            tree_->setFocus();
            return;
        }
        return;
    }
    if (subtask) { startSubtask(rowOf(ref.slug, ref.group, ref.title, ref.nth, ref.done)); return; }
    if (!day && !marking && !moving && !removing && list.isEmpty()) return;
    todo::Undo undo;
    const auto change = [&](todo::Document &changed) {
        const int at = locate(changed, ref);
        if (at < 0) return false;
        if (day) {
            // The time goes along unless that would make the task late at once.
            todo::Due next{*day, {}};
            if (day->isValid() && due.timed() && QDateTime(*day, due.time) > time) next.time = due.time;
            return changed.setDue(at, next);
        }
        if (marking) return changed.setImportant(at, important);
        for (int i = 0; i < changed.groups().size(); ++i)
            if (!changed.groups()[i].done && changed.groups()[i].name == group) return changed.move(at, i, -1, today);
        return false;
    };
    const auto find = [&](const todo::Document &changed) { return locate(changed, ref); };
    const bool written = removing ? store_.removeTask(ref.slug, find, &undo)
        : !list.isEmpty() ? store_.moveTask(ref.slug, find, list, &undo)
        : store_.edit(ref.slug, change, &undo);
    if (!written) {
        // Choosing what a task already has is not a failure.
        auto copy = store_.load(ref.slug);
        if (removing || !list.isEmpty() || locate(copy, ref) < 0 || !store_.error().isEmpty()) report(tr("Could not change the task."));
        return;
    }
    remember(undo, removing ? tr("Task deleted") : !list.isEmpty() ? tr("Moved to %1").arg(nameOf(list)) : tr("Task changed"));
    if (!list.isEmpty()) collapsed_.remove(list + '/');
    refresh();
    emit changed();
}
}
