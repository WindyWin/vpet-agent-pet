# 0068. Todo overview page and list switcher

- Status: Proposed
- Date: 2026-12-14

## Context

The todo panel ([0066](0066-todo-lists.md)) opens on the list of the most recent session. Reviewing the other
projects means picking lists one by one from a dark system menu, or using "All lists", which stacks every task
with no order, no counts and no way to add a task. The menu cannot be searched or driven from the keyboard, and
nothing shows at a glance which project has urgent work.

In real use most open tasks sit in `## Now` with no due date and no `!`, so a page built only around dates and
flags would show nothing useful. The full spec, in Vietnamese, is `docs/design/todo-dashboard-spec.vi.md` at the
repository root, with mockups `todo-dashboard-concept-v2.png` and `todo-dashboard-mockup-v3.png`.

## Decision

- **An Overview page replaces "All lists"** and is where the panel opens. It shows every open task, grouped by
  project: the latest session's project first, then the others by name (`QCollator`), the shared Inbox last.
  Empty lists fold into one "Empty lists (N)" row. There is **no per-project cap**: the panel does not hide
  work, and projects collapse.
- **Urgent work is a filter, not a section.** "All N / Needs attention M" chips at the top appear only when a
  task is overdue, due today or marked `!`. Each task is shown once, so ticking or undoing never makes a
  second copy vanish. Inside a project urgent tasks sort first, as the list page already does.
- **Rows behave the same on both pages**, through the same delegate: tick, rename, note, delete, undo, and a new
  row menu (due date presets, important, move to group, open list, delete). `Document` gains `setDue` and
  `setImportant`, which edit the token in place like `rename`.
- **Adding from the Overview needs no extra step.** The existing composer gets a target line, "Into: <list> ▾",
  defaulting to the latest session's list, else the Inbox. The + on a project header retargets it; a draft
  keeps its target when a new session arrives. No `#project` syntax, since `#` appears in task text.
- **The new-folder question becomes a strip** on the Overview (create, link, dismiss, never ask) instead of a
  full page, so the panel stays usable.
- **A searchable switcher popup** (`Ctrl+K`) replaces the system menu, in the panel's colours: Overview, latest
  session, recently opened, all lists, new list. Search ignores case and diacritics (NFD, with `đ` → `d`).
  Recently opened lists (three slugs) persist in `todo/state.json` as `recent_lists`.
- **Reopening within 120 seconds returns to the page, scroll position and selection** the panel closed on;
  later it opens on the Overview. A due reminder still opens straight to its task.
- **The chip counts open tasks across all lists** and turns amber for an overdue task anywhere. It no longer
  follows the shown list or the session, so the number does not jump when the panel opens.
- **Load nudges instead of caps.** From 15 and from 30 open tasks the Overview shows a joking line in the pet's
  voice (one per day, dismissable until the next level). Adding the task that crosses a level upward raises a
  new `todo-heavy` trigger (surprise class, level only, at most once per level per day, recorded in
  `todo/state.json`); the catalog decides what plays, VPet maps an existing reaction, and packs may override it.
  No speech bubble.
- Undo is kept across page changes; each entry already carries its file and before/after text.
- The panel grows to 380 × 520, bounded by the screen's available geometry.
- Thresholds (120 s, 15, 30) are constants, to be tuned after use; none goes into Settings.

## Consequences

- One panel page and one mode (`allLists`) go away; `rebuild()` splits into an overview tree and a list tree.
  A new `desktop/todo_switcher` widget and a target line in `TodoComposer`; no new target or library.
- The Overview reads every list file on each build, as "All lists" does; a test bounds 30 lists × 100 tasks at
  50 ms.
- The cue vocabulary and trigger table gain `todo-heavy`, documented in `docs/plugins.md`. Task text still never
  leaves the machine or reaches hooks, events, logs or the recap.
- New strings need Vietnamese translations, including the pet's load lines.
- Deferred: moving a task to another list (one store operation over two files), `agent-pet todo open --list X`,
  a `todo-clear` trigger when everything is done.

## Validation

Each implementation phase appends its dated evidence here.
