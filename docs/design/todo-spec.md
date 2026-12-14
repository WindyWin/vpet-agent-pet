# Todo lists: spec

- Status: phases 1 to 3 built (2026-12-13).
- UI concept: [`todo-panel-mockup-v4.png`](todo-panel-mockup-v4.png).
- Decisions: [ADR 0066](../../starter/docs/adr/0066-todo-lists.md). When a phase ships, its evidence is
  appended there, and the user guide goes into `starter/README.md`.

## Goal

A todo list the user reaches in one click from the pet, kept as plain Markdown files they can also edit,
sync or commit elsewhere. One list per project, with due dates, an important flag, reminders, notes and
pasted screenshots. The pet celebrates finished tasks and reminds about due ones without competing with
sessions that need the user.

It is built into the app, not a plugin pack: packs are data only (ADR 0033) and cannot add windows.

## Phases

| Phase | Scope |
| --- | --- |
| 1 | Per-project files, folder matching and linking, Checklist and Markdown views, counter chip, pin, menu and tray entries, keyboard, Done section, undo, reload on outside change, `agent-pet todo` CLI, celebration on tick |
| 2 | `!` important, `@` due dates and shorthands, sorting, amber overdue counter, due reminders with Snooze, the morning "N due today" line |
| 3 | Notes under a task, pasted and dropped images, thumbnails, image cleanup |
| Later | Search, "Copy as prompt", sending a task to a session (tmux, then Konsole), reading Obsidian Tasks dates, recurring tasks, cross-project filters |

## Storage

**Markdown files are the only stored copy of the tasks.** The app reads every list into memory and sorts,
groups and filters there. App-only state lives in a separate small JSON file. No database.

Folder `<AppData>/todo/` (`~/.local/share/agent-pet/todo/` on Linux, as for `plugins/`), separate from
`preferences.json`, so todo writes never race the settings re-read-before-save:

```text
todo/
  projects.json            lists, their names and linked folders
  state.json               app-only state per task (snooze, reminded)
  agent-pet.md
  api.md
  inbox.md                 tasks with no project
  archive/agent-pet.md     cleared Done sections, deleted lists
  images/agent-pet/review-pr-1.png
```

### List file

```markdown
## Now
- [ ] Review PR ! @2026-12-13 15:00
  Sidebar overlaps the header on small screens.
  ![](images/agent-pet/review-pr-1.png)
- [ ] Write release notes @2026-12-18

## Next
- [ ] Update docs

## Done
- [x] Fix focus bug ✓2026-12-13
```

- A **task** is a top-level line `- [ ] ` or `- [x] ` (also `*` and `[X]`), so GitHub task lists and
  Obsidian checklists read as they are. A `##` heading starts a group. Indented lines under a task are its
  **note** (phase 3).
- **Round trip**: every line the parser does not understand (front matter, other headings, paragraphs,
  nested lists) is kept byte for byte, in place. Editing a task rewrites only that task's lines. Line
  endings and a missing final newline are preserved.
- **`!`** marks a task important when it is a word on its own. `Fix!` stays text.
- **`@date`** is a due date when it is a word on its own and reads `@YYYY-MM-DD` or `@YYYY-MM-DD HH:MM`,
  in local time. `@nam` and `me@mail.com` stay text.
- Tokens may be anywhere in the line; the title is the line without them. The app writes them at the end,
  as `! @date`.
- A new list starts with `## Now` and `## Next`. Groups are whatever headings the file has; none are
  hard-coded except `## Done`.
- **Ticking** moves the task to the end of `## Done` (created on first use) and adds `✓date`. Unticking
  moves it back to the first group. **Clear done** moves the Done section to `archive/<slug>.md`.

### projects.json

```json
{
  "schema_version": 1,
  "lists": [
    { "slug": "agent-pet", "name": "agent-pet",
      "remote": "github.com/you/agent-pet",
      "folders": ["/home/me/Project/agent-pet", "/home/me/wt/agent-pet-fix"] }
  ],
  "ignored": ["/home/me/tmp"]
}
```

A `.md` file with no entry (made by hand) is still listed, with no folders. Written atomically, read again
before every write, like `preferences.json`.

### state.json

What only the app needs, never written into the user's file: `snoozed_until` and `reminded` per task, and
the last day the morning line was shown. Keyed by list slug and the task's normalized title. A task renamed
in another editor only loses its snooze; it still shows as due. Entries for tasks that no longer exist are
dropped on save.

### Why not a database

Sorting and grouping are in-memory work over a few thousand tasks at most; reading every list should take
milliseconds (measured in phase 1's tests). SQLite through Qt SQL would add a module and a driver plugin to
package on three platforms, and the file in another editor would stop being the real thing. Revisit only if
cross-project queries outgrow an in-memory scan.

## Projects: matching a session to a list

Sessions already carry the folder they run in (`project_path`, the hook's `cwd`,
`src/providers/adapters.cpp:303`, kept in `src/sessions/state.cpp`). The hook stays unchanged; all matching
happens in the pet. From that folder:

1. Walk up to the nearest folder with `.git`. If `.git` is a file (a worktree), follow its `gitdir:` and the
   `commondir` there to the main repository.
2. Read `[remote "origin"] url` from the repository's `config`, and normalize it
   (`git@github.com:you/x.git`, `https://github.com/you/x` → `github.com/you/x`).

No `git` process runs. A session's folder is then matched in this order:

| Order | Match by | Covers |
| --- | --- | --- |
| 1 | A folder linked to a list in `projects.json` (the deepest one containing the session's folder) | Anything, including one list per package in a monorepo |
| 2 | The normalized `origin` URL | Moved repos, re-clones, worktrees, the same repo on another machine |
| 3 | The main repository folder | Repos with no remote |
| 4 | The folder itself | Folders that are not repositories |

So `~/work/api` and `~/oss/api` stay separate (different remotes), and a worktree of `agent-pet` shares its
list.

When nothing matches, the panel's next opening shows **Session started in ~/work/api** with **Create list
"api"** and **Add to existing list…** (mockup panel 1); **Not now** leaves it unasked until the next session
there, and **Never for this folder** adds it to `ignored`. The answer is saved as a linked folder. A list's
menu has **Linked folders…** (add, remove; mockup panel 2), **Rename**, **Merge into…** and **Delete** (moves
the file to `archive/`). Slugs are the folder's basename, made unique with `-2`, `-3`; renaming changes the
display name, not the file.

> Since ADR 0068 the panel opens on an Overview, a searchable switcher replaces the dropdown, the question above
> is a strip on the Overview and the chip counts every list: see
> [todo-dashboard-spec.vi.md](todo-dashboard-spec.vi.md), which replaces the parts of this section it covers.

The panel opens on the list of the most recent session; the dropdown offers each list with its open count,
**All lists**, **Inbox** and **New list…**. All lists shows every list grouped by list, with the Markdown view
off.

## Date shorthands (phase 2)

Converted to an absolute date when a task is added or edited (add box, Markdown view on save, CLI), so the
file never holds a relative date.

| Input | Means |
| --- | --- |
| `@30m`, `@2h`, `@1h30m`, `@45min`, `@1hour`, `@2hours` | now + duration, to the minute, with a time |
| `@1d`, `@2d`, `@1w`, `@2w` | today + days, date only |
| `@today`, `@tomorrow`, `@tmr` | date only |
| `@mon` … `@sun` | the next such day; on that same day, a week later |
| `@15:00`, `@9am` | today at that time, or tomorrow if it has passed |
| `@fri 15:00`, `@2d 9:00` | day plus time |
| Vietnamese | `@nay` (today), `@mai` (tomorrow), `@t2` … `@t7`, `@cn`; units `p` (minutes), `g` (hours), `ng` (days), `tuan` (weeks) |

`m` is minutes, never months. Anything else stays text.

## UI

- **Counter chip** at the pet's feet: a checklist icon and the open count of the current list; amber when
  something is overdue (phase 2; red stays for sessions); the icon alone with nothing open. Settings → Pet →
  **Show todo counter** hides it.
- **One click** on the chip toggles the panel. Also: right-click menu **Todo**, tray menu **Todo**, and
  `agent-pet todo open`, which a desktop shortcut can run.
- **Panel**: a tool window beside the pet, placed like `ConversationPanel::place`, closing on an outside click
  unless **pinned**. Header: list dropdown, pin, menu (Clear done, Linked folders…, Open folder, Open in
  editor). Tabs **Checklist** and **Markdown**.
- **Checklist**: collapsible groups (Done starts collapsed, "Done (2)"); rows with a checkbox, a wrapped
  title, an orange `!` (not red: red is the session badge), and a due label (orange today, red overdue, grey
  later). Click the title to edit inline; click elsewhere on the row to open its note (phase 3). Drag to
  reorder within or between groups. A composer at the
  bottom adds to the first group: several lines (title, then note), pasted or dropped pictures, an optional date
  button and time field, **+** or Ctrl+Enter.
- **Sorting** (phase 2): within a group the view shows overdue, due today, important, then the file's order.
  The file is not reordered.
- **Markdown**: the whole file in a `QPlainTextEdit`, saved 600 ms after typing stops and on close; shorthands
  are converted on save. Footer: `agent-pet.md · saved`.
- **Undo**: ticking, deleting and clearing show "Moved to Done · Undo" in the footer for 8 s; Ctrl+Z works too.
- **Keyboard**: typing or Ctrl+N focuses the add box; Ctrl+Enter adds; Up/Down move; Space ticks; Delete deletes
  (with undo); F2 edits; Ctrl+Tab switches views; Esc closes the panel. The panel is its own window, so the
  pet's Escape-quits and Space shortcuts (`pet_window.cpp:245`) do not fire; a test checks it.
- **Outside changes**: the panel reloads when a file changes on disk. If the Markdown view has unsaved text
  then, it shows "Changed outside Agent Pet · Reload · Keep mine" and never overwrites silently.

## Reminders and reactions

- **Tick**: trigger `todo-done` (Celebration class; draws from cue `todo-done`, then `celebrate`). Ticks within
  10 s celebrate once. Remark: "Done! %1 to go." or "All done!".
- **Due** (phase 2): a task with a time raises trigger `todo-due` (Reminder class; draws from cue `todo-due`,
  then `water`, then `eye-break`) at that time. Date-only tasks do not ring. The bubble names the task and has
  **Done** and **Snooze** (15 min, 1 h, Tomorrow). It is a confirmable reminder like water and lunch
  (`src/desktop/snooze.h`): it waits while a session needs the user, follows mute and snooze, and stays until
  answered.
- **Morning line** (phase 2): at the first activity of the day, "2 tasks due today, 1 overdue." Merged into
  the clock-in reminder when that is on (ADR 0059), never a second bubble.
- Tasks that fell due while the pet was off or the screen was locked do not ring one by one: they show as
  overdue and are counted in the morning line.
- Settings → Alerts and reminders: **Remind me when tasks are due** (on).

## CLI

Headless like `emit` (`src/main.cpp`), Qt Core only. It writes the files itself (same library, atomic save),
then sends a control message to a running pet so it reloads at once. Output is plain English.

```bash
agent-pet todo add "Review PR ! @2d"          # list matched from the current folder, else the inbox
agent-pet todo add --list api "Deploy"
agent-pet todo list [--list X] [--all] [--json]
agent-pet todo done <number|text>
agent-pet todo open                           # toggles the panel in the running pet
```

Agents can run it from their own shell tool, so a session can add a task with no hook change.

## Architecture

| Target | Change |
| --- | --- |
| `pet_todo` (new, Qt Core only) | `src/todo/`: `document` (line-preserving model; parse, edit, serialize), `due` (`parseDue(text, now)`, labels), `projects` (git root, worktree, remote normalization, matching, `projects.json`), `store` (folder layout, `QSaveFile` writes, `QFileSystemWatcher`, `state.json`, archive, images), `schedule` (next due time, overdue, morning summary; clock injected) |
| `pet_ui` | `desktop/todo_panel.*` (panel, checklist view, markdown view, link prompt, linked folders), `desktop/todos.*` (follows the session, watches the files, opens the panel); `PetWindow` paints the chip in its own window, adds the menu and tray entry; Settings toggle |
| `main.cpp` | `todo` subcommand, linking `pet_todo` and `pet_events` only |
| `ipc` | a `todo` control message (`reload`, `open`) beside the event datagrams; protocol v1 events unchanged |
| `animation` | triggers `todo-done`, `todo-due` in `triggers.json`; cues of the same names in `cues.json`, optional for pets |
| `i18n` | a `Todo` context in `src/i18n/contexts.h`; Vietnamese in `agent-pet_vi.ts` |

Rules carried over from the codebase:

- The behavior runtime decides what plays: the todo code submits intents and never selects on the `Player`.
- Todo text never leaves the machine and never goes into the hook, events, logs or the recap.
- Pasted images (phase 3): `QClipboard` image data or a dropped image file is saved as PNG under
  `images/<slug>/<task>-N.png`, downscaled to 2560 px on the long side, at most 4 MiB, and `![](…)` is added to
  the note. Notes are shown through the existing `markdownHtml` (`src/desktop/conversation_text.h`), so raw HTML
  stays off. Images no list references are removed on Clear done, on Delete and from **Clean up images**.

## Libraries

No new dependency. Everything is in Qt 6.5, which the app already requires.

| Need | Used |
| --- | --- |
| Line parsing, date shorthands | `QRegularExpression`, `QDateTime`, `QLocale` (our own parser and tests) |
| Safe writes, outside changes | `QSaveFile`, `QFileSystemWatcher` |
| Git root, worktree, remote | `QDir`, `QFile`, reading `.git`, `commondir` and `config` as text |
| Views | Qt Widgets, `QPlainTextEdit`; `QTextDocument` Markdown (md4c, bundled in Qt) for notes only |
| Pasted images | `QClipboard`, `QMimeData`, `QImage`, `QImageWriter` |
| Opening files and folders | `QDesktopServices` |

Considered and not used:

| Option | Why not |
| --- | --- |
| SQLite (Qt SQL) | A module and driver to package on three platforms, and the Markdown file would stop being the source of truth |
| cmark, md4c, other Markdown parsers for the list | They rebuild the document and do not keep unknown lines byte for byte |
| A date parsing library | No maintained C++ one covers these shorthands; the closest ([notmuch's C parser](https://notmuchmail.org/pipermail/notmuch/2012/012020.html), Rust's [interim](https://docs.rs/crate/interim/latest) and [fundu-gnu](https://docs.rs/fundu-gnu/0.4.1/src/fundu_gnu/lib.rs.html)) would cost more to bind than the parser |
| libgit2 or running `git` | Three small text files give the root and the remote |
| KDE global shortcut (kglobalaccel) | Linux only; users bind `agent-pet todo open` in their desktop instead |

Formats supported: GitHub task lists and Obsidian checklists as they are; Obsidian Tasks dates (`📅 2026-12-14`)
are read later. todo.txt is not supported.

## Tests

- `todo` suite (Qt Test, no GUI): round trip of a corpus of real files; edits touching only their lines; `!` and
  `@` word-boundary cases; `parseDue` table with a fixed clock, English and Vietnamese, month ends, leap days
  and DST; git root, worktree and remote normalization in temporary folders; matching order and the deepest
  linked folder; outside-change detection; `state.json` pruning; schedule (due, overdue, missed while off,
  morning summary); load time of 5,000 tasks.
- `todo-ui` suite (offscreen): chip count and colour, toggle and pin, link prompt, ticking moves to Done and
  celebrates once for a batch, undo, keyboard (Escape never quits the pet), Markdown save, the outside-change
  prompt.
- CLI against a temporary data folder and a real receiver, like the `emit` tests.
- Translations: new strings translated, `check_translations.py` clean.
