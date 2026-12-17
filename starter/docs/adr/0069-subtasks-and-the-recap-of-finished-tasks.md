# 0069. Subtasks, finished tasks in the daily recap, and bubbles that lay out their message

- Status: Accepted
- Date: 2026-12-15

## Context

A task is often several steps, and the todo lists had no way to say so short of a note holding a checklist the
panel did not understand. The daily recap ([0018](0018-daily-recap.md)) told what the agents did and nothing
about what the user finished, though the lists know it. And the pet's bubbles showed every message as one bold
run of plain text, so a recap with a dozen lines or a question with a line of detail under it was hard to read.

## Decision

**Subtasks are checkbox lines under a task, in the file.** `  - [ ] write tests` (or `*`, any indent) directly
under a task line is one of its subtasks; one level only. `Task::subtasks` lists them, `Task::note` is what is
left of the indented lines, and `Task::body` is all of them, which the note page edits and a move to another list
carries. Nothing is stored apart from the file: a subtask's tick is `[x]` and, like a task's, a ` ✓YYYY-MM-DD`
date. A line in a fenced block of the note is not a subtask. Editing a subtask rewrites only its own line, and
subtasks move, delete and archive with their task because they are part of its block. A subtask is words and a
box: `!` and `@` in it stay text, so only tasks ring or sort.

- The panel shows the subtasks of an open task as child rows with a small box, and a `2/3` chip on the task
  (green when all are ticked). A finished task shows its chip and no rows. Ticking the last subtask does not tick
  the task, and a subtask is not a celebration: `ticked` stays a task event.
- **Add subtask** is in a task's menu. The box opens under the task and stays open for the next one after each
  Enter; Esc or an empty box ends it. Lines starting `- [ ]` in the add box's note (or the note page, or the
  Markdown view) are subtasks too, which is also how `agent-pet todo add --sub TEXT` writes them.
- `agent-pet todo list` prints them under their task (`[x]`/`[ ]`), `--json` adds a `subtasks` array.

**Finished tasks are read from the files when the recap is shown, not counted.** `Store::finishedOn(day)` reads
the lists, the inbox and `archive/`, where Clear done and deleted lists go, and returns the titles of the tasks
whose tick date is that day and how many subtasks were ticked. This follows ticking, unticking and edits made
outside the app, and needs nothing new in `recap.json`. `TodoHub::doneToday()` hands it to the monitor, which
passes it to `Recap::summary` and `Recap::breakdown` ("Today: 3 turns across 2 projects · 4 tasks done · …", then
"4 tasks done" with up to five `✓ title` lines and the subtasks' count). A day with finished tasks and no agent
work has a recap, and the go-home reminder adds the summary when either exists.

- **Privacy.** [0066](0066-todo-lists.md) kept todo text out of the recap. The recap file still has counts of
  agent work only; the titles are read from the user's own files for the bubble each time and are never stored.
  The tray notification, which the desktop keeps, says the number of tasks and not their titles.

**Bubbles lay out their message.** `NoteBubble::text()` stays the plain words. The label draws a message of
several lines as a bold headline with the rest below it in a lighter ink (cut after eight lines), escaped, and a
message that comes with a `card` as that rich text: the recap's breakdown has its project counts in a right-hand
column, a section for the finished tasks with a tick before each, and "and N more" past six projects or five
tasks. One line looks as it did.

## Consequences

- A checklist typed in a note now reads as subtasks. The note page edits `body`, so what is typed is what is
  saved, but a row's preview skips the subtask lines.
- Titles in the bubble are the only place a todo's text reaches the recap, for as long as the bubble is up.
- A deeper nesting is listed flat, with its indent kept.
- New strings are translated into Vietnamese (`1 task done`, `Add subtask` and others).

## Validation

### Subtasks, recap and bubble evidence — 2026-12-15

Linux (Arch, Qt 6.12.1), offscreen: `ctest` passes all 37 suites. `todo` adds parsing (bullets, indents, tick
dates, code blocks, fixed line edits, adding after the last line, moving with the task, the note page's
replacement, `finishedOn` with a cleared Done, and `agent-pet todo add --sub` / `list`). `todo-ui` adds the child
rows and chip, ticking and deleting by key, Ctrl+Z, the menu's Add subtask with the box reopening, editing and
ticking by click, subtasks typed in the add box, a move to another list, the recap with finished tasks (and that
`recap.json` holds none), and the bubble's headline, escaping, cut and card. `event-tests` adds the summary and
breakdown with tasks, with escaping, long titles and no titles. The panel, the recap card and the headline bubble
were looked at in offscreen renders. Not tried on a desktop: dragging a task that has subtasks, and the tray text.
