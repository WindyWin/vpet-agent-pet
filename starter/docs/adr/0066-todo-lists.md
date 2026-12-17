# 0066. Todo lists in Markdown, one per project

- Status: Accepted; built (phases 1 to 3)
- Date: 2026-12-13

## Context

Users want a todo list next to the pet, one per project they work on with Claude Code or Codex, with due
dates, an important flag, reminders and pasted screenshots. Plugin packs cannot provide it: they hold only data
and cannot add windows ([0033](0033-plugin-packs.md)). The lists should stay readable and editable outside the
app, and the feature must not compete with sessions that need the user or change what the hook sends. The full
spec and UI concept are in `docs/design/todo-spec.md` and `docs/design/todo-panel-mockup-v4.png` at the
repository root.

## Decision

- **Built in**, in a new Qt Core library `pet_todo` (`src/todo/`) shared by the GUI and a headless
  `agent-pet todo` subcommand. The panel and counter chip live in `pet_ui`.
- **Markdown is the only stored copy of the tasks**: one file per list in `<AppData>/todo/`, GitHub
  task-list syntax, `## ` groups, `!` for important and `@YYYY-MM-DD[ HH:MM]` for a due date. Lines the parser
  does not understand are kept byte for byte. Sorting, grouping and filtering happen in memory. App-only state
  (snoozes, given reminders) goes into `todo/state.json`, list metadata and linked folders into
  `todo/projects.json`; neither is in `preferences.json`.
- **No database and no new library.** SQLite would add a Qt module and driver to package and make the files a
  copy; Markdown libraries do not round-trip unknown lines; no C++ library covers the date shorthands. Qt 6.5
  provides the rest.
- **Relative dates are converted on entry** (`@2d`, `@1h30m`, `@fri`, Vietnamese forms), so files hold only
  absolute local dates.
- **Projects are matched in the pet, from the session's `project_path`**: a folder the user linked, then the
  normalized `origin` remote, then the main repository folder (following worktrees), then the folder. The `.git`
  files are read as text; no `git` process runs. An unmatched folder asks once to create a list or join one.
  The hook and protocol v1 are unchanged.
- **The behavior runtime decides what plays.** Ticking raises the Celebration-class trigger `todo-done`; a due
  task with a time raises the Reminder-class trigger `todo-due`, a confirmable reminder that waits for sessions
  and follows mute and snooze. Cues of the same names are optional for pets and fall back to `celebrate` and
  `water`/`eye-break`.
- **Todo text never leaves the machine**: not in the hook, events, logs or the recap file. (Amended by
  [0069](0069-subtasks-and-the-recap-of-finished-tasks.md): the recap bubble shows today's finished titles, read
  from the lists when shown.)

## Consequences

- Lists can be edited in any editor and synced or committed as plain files; the app must handle outside
  changes and never overwrite them silently.
- Task identity for app state is the list plus the normalized title, so renaming a task elsewhere drops its
  snooze.
- Agents can add tasks with the CLI from their own shell tool, without a hook change.
- Sending a task to a running session is left for later (feasible for tmux, possibly Konsole; not for plain
  terminals, VS Code, macOS or Windows).
- New strings need Vietnamese translations; two triggers and cues join the vocabulary.

## Validation

Each phase appends its dated evidence here.

2026-12-13, phase 1, Linux (Arch, Qt 6.12.1):

- `ctest`: all 37 suites pass, including the new `todo` (round trips, line-preserving edits, git and worktree
  matching, store, undo, and `agent-pet todo` against a temporary data folder and a real receiver) and `todo-ui`
  (offscreen: chip, link prompt, ticking, undo, keyboard, Markdown saving, outside changes, the pet's remark).
- A `AGENT_PET_PORTABLE_CORE` build of `todo-tests` passes without the application.
- Parsing a file of 5,000 tasks with notes took 5 ms.
- The panel, chip and project prompt were looked at in offscreen renders. Not yet tried on a desktop: placement,
  closing on an outside click (X11 and layer-shell Wayland), dragging rows and the folder dialog. Not built on
  macOS or Windows.

The counter chip is painted inside the pet's own window rather than a second one, so it follows the pet, walks
and hides with it without extra surface handling; click-through makes it unclickable like the rest of the pet.

2026-12-13, phase 2, Linux (Arch, Qt 6.12.1):

- `ctest`: all 37 suites pass. `todo` adds word-boundary cases for `!` and `@`, the shorthand table with a fixed
  clock (English and Vietnamese, month and year ends, a leap day, a clock change), the schedule (ringing, snooze
  across a restart, a gap, pruning, the morning counts) and dates through the CLI. `todo-ui` adds sorting and
  labels, the amber chip, shorthand entry in the add box, inline editor and Markdown view, and the reminder through
  the monitor (Done, Snooze, a click on the words, a waiting session, the setting, the morning line alone and with
  the clock-in question).
- Offscreen renders of the rows, the chip and the reminder bubble were looked at. Not yet tried on a desktop.

Decisions made while building it:

- A reminder comes back like the water one: ignored for a minute it asks again after 10 minutes, three times in
  all, then stays overdue in the list.
- Only **Done** ticks the task. A click on the words opens the list, since a stray click must not finish work.
- **Tomorrow** snoozes to the task's own time the next day; 06:00 would mostly pass with the computer off.
- Times pass the schedule only while it watches: a check more than a minute after the last one rings nothing
  that fell due between them.
- The Markdown view converts shorthands only on lines typed there, and leaves the cursor's line until the cursor
  leaves it, so `@1h` is not converted before `30m` follows.
- One setting turns off both the reminders and the morning line.

2026-12-13, phase 3, Linux (Arch, Qt 6.12.1):

- `ctest`: all 37 suites pass. `todo` adds note parsing and rewriting (indent and line endings kept), picture
  naming and links, removal with a deleted task, moving with cleared and deleted lists, cleaning, undo, and
  paths outside `images/`. `todo-ui` adds the note page (click and Right key, formatted view, autosave, outside
  changes, a task that vanished), pasting into the note, onto a row and into the Markdown view, a synthetic drop
  on a row, and that pictures outside the folder are not read.
- Offscreen renders of the rows and the note page were looked at. Not yet tried on a desktop: pasting a real
  screenshot and dragging a file from a file manager or browser.

Decisions made while building it:

- A note is a page of the panel rather than a row that unfolds, so that a long note and its pictures have room.
- A picture that an archived list still links to moves to `archive/images/` instead of being deleted: the
  archive is there so that nothing is lost, and the same relative link works from it. Only a deleted task's
  pictures and those no file mentions are removed, both with Undo.
- Editing a link out of a note leaves its file until **Clean up pictures**.
- A picture the note names outside `todo/images/` (a web address, another path) is never loaded; its address is
  shown.
- A paste that carries words as well as a picture of them (spreadsheet cells) stays words.

2026-12-14, after first use: pictures could not be pasted into the one-line add box, and dating needed the
shorthands. The add box became a composer: several lines (title, then note), pasted and dropped pictures filed
only when the task is added, an optional date button and time field, and **+** or Ctrl+Enter to add. Enter
alone now starts a new line. A picked day replaces one written in the title; a written time stays unless the time
field has one. `ctest` passes all 37 suites, with `todo-ui` covering the composer; pasting a real screenshot has
not been tried.

2026-12-14, pictures on the note page: 64 px thumbnails were too small to read, and clicking one did not open
the user's viewer. The note view now shows the pictures at its width, never larger than they are, and the panel
grows to 520 × 640 (bounded by the screen) while such a note is open. Thumbnails remain while editing.

- The viewer: on native Wayland with KDE, `QDesktopServices::openUrl` returned true and started no program
  itself: it hands the file to the desktop portal, which asks "Open with" until the same application has been
  picked three times for that type (its permission store held `org.kde.gwenview`, 2 of 3, for `image/png`),
  whatever the default is. On Linux the todo panel
  now runs `xdg-open`, without the pet's `QT_QPA_PLATFORM` and `AGENT_PET_LAYER_SHELL` in its environment, and
  falls back to Qt where `xdg-open` is missing.
- Re-rendering the note from inside the view's resize event crashed Qt (`QTextDocument::setHtml`); it is now
  queued and keyed on a width that ignores whether the scrollbar is shown.
- With a stand-in default viewer on KDE Wayland, a click on a picture started it in 12 of 12 runs.

2026-12-14, rows: the small mark at the end of a row did not say whether a task had a description or pictures. A
task with a note now has a second line under its title, the note's first line without the Markdown, led by a
picture mark when there are pictures (with their count above one). The line opens the note; the faint mark on
hover remains for tasks without one. `todo-ui` checks the line's text, the counts, the row height and the click.
