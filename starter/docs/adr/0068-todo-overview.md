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
- The Overview reads every list file on each build, as "All lists" does; 30 lists × 100 tasks should build in
  about 50 ms.
- The cue vocabulary and trigger table gain `todo-heavy`, documented in `docs/plugins.md`. Task text still never
  leaves the machine or reaches hooks, events, logs or the recap.
- New strings need Vietnamese translations, including the pet's load lines.
- Deferred: moving a task to another list (one store operation over two files), `agent-pet todo open --list X`,
  a `todo-clear` trigger when everything is done.

## Validation

Each implementation phase appends its dated evidence here.

### 2026-12-14: phase 1 (Overview and switcher)

- Built: the Overview (session strip, projects, empty lists, empty states, load line), the switcher with its
  search and `recent_lists`, the folder strip instead of the Prompt page, reopening within 120 s, the all-lists
  chip, undo across pages, and 380 × 520 bounded by the screen.
- Brought forward from phase 2: the composer's target line, a project's + and the switcher's target mode. The
  Overview is where the panel opens, so without them phase 1 could not add a task there.
- Differs from the spec: a task's note page is kept on reopening within 120 s, as before, so that a screenshot
  can be taken for it. Folder and naming pages return to the main page as specified.
- `state.json` gained one writer that keeps the other keys; the reminders' schedule used to rewrite the file.
- On Linux, Release build: `ctest` 37/37, `todo-ui` 51 cases offscreen. Building the
  Overview of 30 lists × 100 dated tasks took 45–50 ms; the test allows 1 s so that a slow CI runner passes.
- Layout checked from offscreen renders in Vietnamese against mockup v3. Not yet tried on a live desktop, on
  Wayland layer-shell, macOS or Windows.

### 2026-12-14: phase 2 (row menu, attention filter, reactions)

- Built: `Document::setDue` and `setImportant`, the row menu on both pages (⋯, right button, Menu key,
  Shift+F10), the "Needs attention" filter, and the `todo-heavy` trigger with a VPet pool (`startled`).
- Added to the decision, asked by the user: opening a finished task again plays the `todo-undone` trigger. A
  trigger may now end its cue list with a state cue, whose state every pet has, so `todo-undone` falls back to
  the `error` state and pets installed before this need no change. Ticking already played `todo-done`; a drag
  into or out of Done now does the same as the box.
- Differs from the spec: the trigger carries no level, since the rule table has no way to tell them apart. A
  level counts as announced even when a session needing the user kept the reaction from playing. The filter
  gives way when a task is added that it would hide.
- Not covered: unticking in the Markdown view or in another editor is not noticed.
- On Linux, Release build: `ctest` 37/37, `verify_assets.py`, `todo-ui` 58 cases offscreen.

### 2026-12-14: phase 3 (all done, list shortcuts, moving between lists)

- Built: the `todo-clear` trigger (`todo-clear`, `milestone`, `celebrate`), `agent-pet todo open --list NAME`
  (the control message gains an optional `list`, which an older pet ignores), and `Store::moveTask` behind the
  row menu's "Move to list", which writes the new list before taking the task from the old one and undoes both.
- The folder question is one row: the folder's name, with its path on hover, and "Create" in place of
  "Create <name>". With the question, the filter and the load line all up, the list had room for about five rows.
- Not done: the thresholds (120 seconds, 15 and 30 tasks) wait for real use.
- On Linux, Release build: `ctest` 37/37.

### 2026-12-15: fix (editing a task by clicking its words)

- Bug: a click on a task's words opens the editor from the delegate, inside the view's `mouseReleaseEvent`, which then
  resets its state to `NoState`. `TodoTree::editing()` was false while the editor was open, so Return reached
  `keyPressEvent`, which opened the editor again and reset it to the old title: what was typed was lost, on the Overview
  and on a list page alike. F2 and Enter start the edit outside a mouse event, so they kept working.
- Fix: `TodoTree::mouseReleaseEvent` puts the state back to editing when an editor is open after the base class ran.
- Test: `aClickOnTheWordsEditsATask` (red before, on both pages). On Linux, Release build: `ctest` 37/37.
