# Agent Pet

A small starting repository for a desktop pet that reacts to Claude Code and Codex activity. The sprite files are bundled here, so development can proceed without a local VPet installation.

The current asset pack contains **1,748 PNG files in 176 animation sequences (250.59 MiB)**. They cover idle (with two alternate loops, a few idle fidgets, and happy and droopy moods), thinking, reading, working, running commands, editing, delegating, browsing and searching, a getting-ready beat when a turn starts, waiting for input, tool errors, several ways to celebrate a finished turn, sleeping, startup, closing, the original dragging animation, reactions to being petted, thrown and pushed against a screen edge, a few easter eggs, walking, crawling and climbing, jump rope for Break Buddy, and eating and drinking with reminders. [animations.json](assets/vpet/animations.json) maps each state to its sequences, records frame durations, and lists the idle variants, fidgets, mood art, reaction cues, touch hit boxes and moves. [manifest.json](assets/vpet/manifest.json) records every file's size and SHA-256 hash.

[available-animations.json](assets/vpet/available-animations.json) catalogs the **391 remaining sequences and 3,851 frames** from the original character pack. Each entry gives its upstream folder, category, frame count, size, and timing status. These are references for future work; their PNG files are not included here. To add one later, run `python3 scripts/add_sequences.py IDEL/yawning/Nomal …` against a copy of the upstream VPet tree (`--source`; the full archive next to this folder is the default). It copies the frames, updates the manifest and both catalogs, and leaves you to map the sequences in `animations.json`, which `scripts/verify_assets.py` then checks. Retain the artwork notices.

This folder is ready to become its own repository:

```bash
cd agent-pet/starter
python3 scripts/verify_assets.py
git init
```

The asset verifier uses only Python's standard library and works from any current directory. M3 local events and session tracking are implemented alongside the M2 animation and desktop controls. M4 provider adapters and integration setup are implemented; live-client acceptance remains open. M5 alerts and minimal settings are implemented. M6 adds the release package, installer and CI. See [PLAN.md](PLAN.md) and the [architecture overview](docs/architecture.md) and [decision records](docs/adr/README.md).

## Additional coding tools

OpenCode and Antigravity integrations are available experimentally in **Settings →
Agents**. Enable the desired tool and restart it. The CLI also supports
`integration preview|enable|inspect|disable --provider opencode|antigravity`.
OpenCode uses a bundled plugin; Antigravity uses its native hooks. Under each
enabled tool, Settings says when the pet last heard from it, so a client that was
not restarted shows at once. Antigravity sends no session end, so a session whose
`agy` process has quit leaves the list a minute or two later (a killed Claude Code
or Codex does too); one the pet cannot check still expires after 30 minutes. Live client
acceptance is pending; see [setup, coverage and limitations](docs/integrations.md#opencode-and-antigravity-experimental).

## Waiting for background jobs

When Claude ends a turn with background tasks still running, the pet uses its idle
animation and the session says **Waiting**. It shows no completion celebration or
“Needs input” bubble for idle notifications during the wait. Approvals still show
normally. Once Claude resumes and finishes without background work, the pet gives
its normal finished reaction and counts one turn, including the waiting time.
Jobs without events for 30 minutes still expire. This feature uses Claude's
`background_tasks` Stop field; Codex has no equivalent signal. See
[ADR 0026](docs/adr/0026-background-waiting.md) for validation status.

## Plan limits

The session popup ends with a "Plan limits" footer showing how much of each
provider's subscription limit the account has used: a ring for the shortest
window (5 hours), the weekly or monthly figure beside it and the reset times,
one row per provider, with every window in a tooltip and a "Refresh" button for
an immediate check. It reads the sign-in that the Codex or Claude Code CLI already keeps on
this computer (never renewing or changing it) and asks only
`chatgpt.com/backend-api/wham/usage` and `api.anthropic.com/api/oauth/usage`
about that account's quotas. No token, usage number or account identity is
stored on disk or reported to anything else; limits are account-wide, so they
never describe one session's token count. A sign-in that is missing, expired
or locked behind the macOS Keychain says so instead of guessing. See
[ADR 0046](docs/adr/0046-quota-panel.md).

## Build and run

From this directory, install CMake 3.22+, Ninja, a C++17 compiler and Qt 6.5+
Widgets/Test/Network/DBus/LinguistTools, libarchive and X11 development packages, then run:

```bash
python3 scripts/verify_assets.py
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_INSTALL_LIBDIR=lib
cmake --build build -j 4
ctest --test-dir build --output-on-failure
./build/agent-pet
```

To build only portable libraries and tests, without the application, native
backends or Linux packaging (Qt Core/Gui/Test required):

```bash
cmake -S . -B build-core -DAGENT_PET_PORTABLE_CORE=ON
cmake --build build-core -j 4
ctest --test-dir build-core --output-on-failure
```

This checks platform boundaries. Full application builds run on Linux, macOS and Windows.
See [platform services and extension points](src/platform/README.md).

On macOS (11 or newer), install Ninja and Qt 6.5+ (for example with Homebrew or
the Qt online installer); X11, D-Bus and libarchive are not needed:

```bash
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_PREFIX_PATH="$(qmake -query QT_INSTALL_PREFIX)"
cmake --build build -j 4
ctest --test-dir build --output-on-failure
./build/agent-pet
```

Releases add `-DCMAKE_OSX_ARCHITECTURES="arm64;x86_64" -DCMAKE_OSX_DEPLOYMENT_TARGET=11.0`
for one universal app. On macOS, **Open** selects tmux and herdr panes but cannot
bring windows forward yet, and updates are announced but installed by hand; see
[macOS](docs/install.md#macos) and the [design notes](docs/adr/0020-macos-port.md).

On Windows (10 1809 or newer, x64), build from a Visual Studio 2019/2022 developer
prompt with Ninja and Qt 6.5+ for MSVC 2019 64-bit:

```powershell
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_PREFIX_PATH="C:\Qt\6.5.3\msvc2019_64"
cmake --build build
ctest --test-dir build --output-on-failure
.\build\agent-pet.exe
```

Windows builds `agent-pet.exe` (the pet, no console window) and `agent-pet-cli.exe` (the
same program for hooks and commands). Updates are announced and installed with the setup
program; see [Windows](docs/install.md#windows) and the
[design notes](docs/adr/0024-windows-port.md).

Left-drag to move; the original Raise animation plays while dragging and returns
to the prior state on release. Right-click for the running sessions, the recaps,
mute, always-on-top, Settings and Quit; **More** holds the animation preview,
temporary click-through, recovery, updates and artwork terms. Settings is split into
Pet, Alerts and reminders, Agents, Plugins, and General pages. A tray
icon appears on supported desktops: left-click hides or shows the pet (it keeps
monitoring while hidden), its tooltip shows session status and its icon carries
the attention badge. Click-through automatically ends after 15 seconds. Space
switches idle/thinking and Escape quits when the pet has focus.

`./build/agent-pet --preview` opens the developer preview, where every bundled
state can be selected. It shows the active sequence, phase, frame duration,
transition history and decoded-frame cache use; you can pause and step frames.
`--state thinking` starts with another state. `--settings` opens the settings
window. Size (80–320 px, default 160), position and always-on-top are saved in the user's application data
directory and restored on restart. Click-through always starts disabled. Closing
settings or preview leaves the pet running. `--pet <id>` runs another installed pet once.
About shows the running pet's artwork credit and terms.
Settings → General → Startup (or `agent-pet autostart enable [--when-idle keep|hide|quit]`)
lets a connected agent's session start launch the pet, and chooses whether it
stays, hides or quits once no sessions remain; see [install guide](docs/install.md#autostart).

## Todo lists

The pet keeps a todo list for each project you work on with an agent. The chip at its feet shows the open
tasks of all lists and turns amber while something is overdue; click it to open the panel (also **Todo** in the pet's and tray menus, or
`agent-pet todo open`, which you can bind to a desktop shortcut). The panel closes on a click elsewhere unless
you pin it. **Settings → Pet → Show todo counter** hides the chip.

- **Overview.** The panel opens on every list at once: the latest session's project first, then the others by
  name, the Inbox last, each with all its open tasks. A project's **›** opens its own page, **+** aims the add
  box at it, and lists with nothing open fold into **Empty lists**. Reopening within two minutes returns you to
  where you were. While something is late, due today or important, **Needs attention** shows just those. From
  15 open tasks the pet says something about the load (✕ hides it for the day), and on adding your 15th or 30th
  it reacts, once a day.
- **Switching lists.** Click the title, or press Ctrl+K, to search lists by name or folder (accents are not
  needed) and see the ones you opened last. **← Overview**, Alt+← or Esc goes back.
- **Projects.** When a session starts somewhere new, a strip on the Overview offers to make a list for that
  folder or add it to one you have. Folders with the same `origin` remote, and Git worktrees, share a list.
  **⋯ → Linked folders…** on a list's page adds or removes folders; a folder inside a repository can have its
  own list.
- **Adding.** Write the task in the box at the bottom and press **+** or Ctrl+Enter (⌘↩ on macOS). The first
  line is the title; Enter starts another, and further lines become the task's note. Paste a screenshot or drop
  an image into the box to attach it (✕ removes one before adding). The **Date** button and **Time** field are
  optional; a time alone means its next coming. The box keeps what you wrote while the panel is closed, so you
  can leave to take the screenshot.
- **Checklist.** Ticking moves a task to Done, and the pet celebrates; unticking it or undoing the tick gets a
  failed face. **⋯** on a row (also the right button, or Shift+F10) sets the due date, marks it important,
  moves it to another group or list, opens its list or deletes it. Ticking the last open task of every list
  gets a bigger cheer.
  Click a title to edit it; on a list's page, drag to reorder or move between groups. Space ticks, F2 edits,
  Delete deletes, Ctrl+Z or **Undo** takes it back, Ctrl+N goes to the add box, Esc steps back and then closes.
- **Important and due.** A lone `!` marks a task important, and `@2026-12-14` or `@2026-12-14 15:00` dates
  it. When adding or editing you can type a shorthand instead: `@30m`, `@2h`, `@1h30m`, `@2d`, `@1w`, `@today`,
  `@tomorrow`, `@fri`, `@15:00`, `@9am`, `@fri 15:00`, or in Vietnamese `@nay`, `@mai`, `@t2`–`@t7`, `@cn` with
  `p`, `g`, `ng`, `tuan` for minutes, hours, days and weeks. The file always holds the date. In each group,
  overdue tasks show first, then today's, then important ones; the file keeps your order.
- **Reminders.** A task with a time asks when it comes, with **Done** and **Snooze** (15 minutes, 1 hour,
  tomorrow at the same time); clicking the words opens the Overview on that task. It waits while a session needs you and follows
  mute and snooze. The first activity of the day says how many are due today and overdue, as part of the
  clock-in question when that is on. What fell due while the pet was off or the screen locked does not ring.
  **Settings → Alerts and reminders → Remind me when tasks are due** turns both off.
- **Subtasks.** Split a task into steps: **⋯ → Add subtask** (the box stays open for the next one, Esc ends it), or
  start a line of the task's note with `- [ ]`. They sit under the task with their own boxes and a `2/3` chip on it;
  click a box to tick, the words to edit, and use Space, F2 and Delete from the keyboard. Ticking them all leaves the
  task open for you to finish. In the file they are indented checkbox lines under the task, so they sync and diff
  like the rest.
- **Notes and pictures.** A task with a note shows its first words under the title, with a picture mark (and a
  count) when it has pictures. Click that line, the row beside the title, or press the Right key, to open the
  note: the indented lines under it in the file, shown formatted until you click them. Paste a screenshot (Ctrl+V) into
  the note or onto a selected task, or drop an image file on either; pin the panel first to drag one from
  another window. Pictures are saved as PNG (2560 px and 4 MiB at most) under `todo/images/`. A note with
  pictures opens in a larger panel and shows them at its width; click one to open it in your default image
  viewer (while editing they are thumbnails). Deleting a task removes its pictures. **Clear done** and deleting a
  list move them to `todo/archive/images/`, where the archived file still finds them. **⋯ → Clean up pictures**
  removes any that no list links to.
- **Markdown.** The same list as text (Ctrl+Tab), saved as you type. Each list is a plain file in the todo
  folder (`~/.local/share/agent-pet/todo/` on Linux, **⋯ → Open folder**): GitHub task lists under `##` headings,
  with anything else in the file left as it is. Edit, sync or commit the files elsewhere; the panel reloads them
  and never overwrites a change made outside without asking.

From a shell, or from an agent's own shell tool:

```bash
agent-pet todo add "Update the changelog"     # the current folder's list, else the inbox
agent-pet todo add --list api "Deploy ! @fri 15:00"
agent-pet todo add --sub "write tests" --sub "tag it" "Ship 1.2"   # a task with subtasks
agent-pet todo list [--list NAME | --all] [--json]
agent-pet todo done 2                         # or part of the title
agent-pet todo open --list api                # the panel on that list; again closes it
```

Task text stays on your machine: it is never part of hooks, events or logs, and never saved in the daily recap
(which only reads today's finished titles from your lists when it shows them).

## Daily clock-in reminder

In **Settings → Alerts and reminders → Clock-in**, turn on **Remind me to clock
in** and tick the **Days** it should ask on (Monday to Friday by default). Turn on
**Start Agent Pet at login** under **General → Startup** to get the reminder when you
sign in. If the pet stays open overnight, it waits for activity on the next day.
**Later** asks again after 10 minutes. **Done** and **Skip today** clear the
reminder for the current local date, even after a restart.

Add your attendance **Page** (an `https://` or `http://` address) and the reminder's
**Done** becomes **Clock in**: it opens the page in your browser and counts as done.
A click on the reminder's words is still a plain Done. **Open clock-in page** in the
pet's menu opens it any time ([ADR 0065](docs/adr/0065-clock-in-days-and-page.md)).

## Local pet folders

Settings → Pet → **Open pets folder** opens the per-user `packs/pets` directory.
Copy a complete pet folder there and restart Agent Pet to refresh the list. Open
Settings, choose its **Local** tile and restart again to play it. `--pet <id>` also
runs a local pet. Invalid display metadata shows its reason and prevents selection;
activation validates all artwork. A missing or invalid saved pet falls back to VPet without
forgetting the choice. About lets you read each installed pet's artwork terms.
These folders survive app updates and download-cache cleanup.

See [Installing a local pet](docs/pets.md#installing-a-local-pet) for the layout,
metadata, validation limits and a minimal fixture. To install a packed pet, see
[importing and removing packs](docs/pets.md#importing-and-removing-packs); source
browsing follows in a later phase.

## Arrival and exit animations

VPet automatically chooses among three original arrival animations and four
normal exit animations, with the familiar door arrival and box exit appearing
more often. Each plays once; arrivals return to idle, and exits close the app.
Agent activity can interrupt an arrival immediately. The separate angry departure
still plays when the pet leaves after repeated pestering. These variants use the
original artwork and timing and require no new setting.

## Idle animation

While nothing needs the pet it no longer repeats one loop forever. Settings → **Idle
animation** chooses how much it does on its own: **Off** (no fidgets or alternate loops),
**Subtle** (the default: a fidget about once a minute) or **Lively** (every 15–25
seconds). Fidgets are short one-shots (a glance aside, boredom, a yawn, a crouch, and
now and then a rare meow). The bigger ones wait for more idle time, and a fidget avoids
repeating the one before it whenever another is eligible. The idle loop itself alternates between three variants.
After ten quiet minutes the pet dozes off, and wakes through its usual end-of-sleep
animation. Any agent activity, error, alert or drag replaces a fidget at once, and a
hidden pet does nothing. Preview any fidget from the right-click menu → More → Preview state
(`fidget_*`). The catalog sections behind this are described in
[the design record](docs/adr/0011-idle-animation.md).

## Active animation

While an agent thinks, reads or works, the pet no longer repeats one short loop.
Settings → **Active animation** chooses how: **Classic** (one loop per activity, as
before), **Subtle** (a calmer variation every 10–18 seconds; a short thinking pause
between tools keeps it at its desk, and switching between reading and working swaps
book and pen without getting up) or **Playful** (the default: variations every 6–12
seconds, pen spinning, and now and then a small happy reaction when it gets to work).
It is independent of Idle animation. Requests, errors, finished turns, pausing and
dragging always take over at once. See
[the design record](docs/adr/0021-active-animation.md).

In Subtle and Playful, uninterrupted thinking switches at the first loop boundary
after 3 seconds to talking to herself, then desk pen-spinning.
The opening progression plays once; the final 5-second pen-spinning animation
loops until the activity changes. After a tool call, an ongoing turn returns
directly to desk thinking through a transition for that tool, without replaying
the opening progression. Finished turns, input requests and errors still take
over. Classic keeps the original thinking loop. This performance is specific to VPet.

The pet also shows *which* work is in flight: running commands, editing files,
delegating a subagent, browsing the web and searching the tree each have their own
state, drawn from the tool the agent started (unknown and MCP tools stay at the
desk). A shell command counts by what it runs, so `grep` searches and `cat` reads; the
command itself never leaves the hook. A turn running several tools shows the most active one. See
[the design record](docs/adr/0052-tool-aware-animations.md).

Each turn opens with a short getting-ready beat before the work settles into its
activity states, so the start of a new task reads differently from the middle. It
is a one-shot moment: it never interrupts a session that needs you, and attention,
an exhausted quota, an error, a destructive command or a finished turn still take
its place. A pet that draws no art for it plays its arrival instead. See
[the design record](docs/adr/0053-turn-choreography.md).

## Mood

The pet also keeps a mood from what your agents do. A run of finished turns makes it
happy, which shows in its idle loop and in some fidgets; repeated tool errors make it
droopy. With no news it drifts back to neutral within a few minutes. A finished turn
is celebrated in one of five ways: a wave, shining cheer, shy reaction, or one of two happy cat-paw gestures. After a long productive stretch (twenty finished
turns without a half-hour break) its tummy rumbles or it looks thirsty, a hint to take
a break, and every hundredth finished turn gets a bigger celebration. Settings →
**Mood** chooses **Off** (always neutral), **Cheerful only** (never droopy) or **Full**
(the default). Preview the reactions from Preview state (`cheer_*`, `snack_*`,
`milestone`); see [the design record](docs/adr/0012-mood.md).

## Touch

A tap on the head pets it; a tap on the tummy pokes it. Hold the cheek for 300 ms to pinch it;
a quick tap on the cheek opens sessions.
Each tap plays a short reaction and then resumes the current session animation.
Click elsewhere on the pet to open the running-sessions list; small pointer movements are allowed.
Hold a touch region for 300 ms to keep reacting until you let go. Holding for more than 50 ms and
moving at least 8 logical pixels from the press turns it into an ordinary drag.
Let go of a drag while still moving fast and the pet is thrown: it
tumbles to the bottom of the screen, lands and gets back up. Push it past the left or
right edge of your screen while it idles and it hides there, peeking out from behind
the edge. Agent activity brings it back out, and so does dragging it away. Settings →
**Touch** turns all of this off, leaving plain dragging. Preview the reactions from
Preview state (`touch_*`, `pinch`, `fall_*`, `edge_*`); see
[the design record](docs/adr/0013-touch-reactions.md).

Throw it five times within 30 seconds, pet it continuously for 8 seconds, or drag and
hold it for 15 seconds, and it gets angry and quits. It stops accepting interactions,
shows a speech bubble explaining why, plays `angry`, pauses briefly so you can read it,
then plays `closing_angry` (a jump and disappearance) before exiting. Normal Quit keeps
its usual animation. Releasing the pet resets the hold timers; throws expire after 30 seconds.
Turning Touch off clears both counters and disables this reaction.

## Easter eggs

A few surprises, on by default. On May 20 the idle pet greets you with a heart, and
on your birthday (Settings → **Birthday**, day and month only) it celebrates, both
when it idles and on the day's first finished turn. Late at night it yawns more, and
the first turn that finishes after 1 AM brings a gentle bedtime note. The pet also
keeps time: at noon every day it invites you to take a lunch break with an eating
animation (eligible until 1:15 PM), on Monday morning it is tired and down about the week, at 4:45 PM on
weekdays it blows bubbles and tells you to get ready to go home, and at 10 PM it
tells you to go to sleep (each once a day, while it is running and visible; like the
wellness reminders, it waits until you are around and nothing else needs you, and
muted alerts hold it).
Lunch and go-home are questions like the wellness reminders below: **Done**, **Later** or **Skip today**.
Settings → **Monday reminder**, **Lunch reminder**, **Go-home reminder** and **Sleep reminder** let
you change these local times; the times above are the defaults. Turns finished
on a Friday evening end in a dance, and a turn that ran for a quarter of an hour or
more gets a bigger celebration. When an agent starts a destructive shell command,
such as `rm -rf` or `git push --force`, the pet jumps; the hook judges the command
itself and sends only that verdict. There is at least one more to find. Settings →
**Easter eggs** turns them all off. The special-day fidgets need idle animation on.
Preview them from Preview state (`love_520`, `birthday`, `dance`, `startled`); see
[the design record](docs/adr/0015-easter-eggs.md).

## Wellness reminders

While you work, the pet reminds you to rest your eyes, drink water, eat lunch and take a movement break. After
20 minutes of activity it says "Look at something far away" and
closes its eyes for a stretch (the 20-20-20 rule); click the note and the pet waits out the 20 seconds, then
cheers. After 60 minutes it drinks from a glass and says "Time for some water 💧"; click to
say you had some and it cheers. At lunchtime VPet eats a sandwich alongside the meal reminder.

Completing a reminder picks randomly, with equal chances, from **six VPet happy reactions**: a shy smile,
shining cheer, wave, dance, hearts or milestone celebration. Water, lunch and go-home reminders celebrate
when you choose **Done**; eye and movement breaks celebrate after their timer finishes. The reaction
returns to idle afterward. Random choices can repeat on consecutive completions.

Each reminder (also lunch and go-home) is a question with
**Done**, **Later** (asks again in 10 minutes) and **Skip today** (until tomorrow).
Ignored, it fades and is asked again after 10 minutes, up to three times, then left until the next
interval. Activity means moving the pointer, sending a prompt, or agent
events while you were around in the last five minutes: a few idle minutes pause the
timers, and ten minutes away (or a locked screen) counts as a break and starts the timers
over. Reminders wait until you have moved the pointer in the last minute, or an agent is working for you
within five minutes of your last input, and while
an alert bubble shows, an agent waits on you or alerts are muted. They skip quiet hours (10 PM to 6 AM, which have the bedtime
note). Settings → **Alerts and reminders** sets the eye break (off, 20, 30 or 45 minutes) and
water (off, 45, 60 or 90 minutes); both are on by default.

**Break Buddy** also offers a 60-second movement break after an hour of active time.
Choose **Start break**, and VPet jumps rope while a note encourages you to move or stretch.
Use **Later** or **Skip today** to defer it, or right-click → **Take a movement break** to start one
whenever you like. Click the note to end it early. An approval, error, lock, snooze, hiding or
handling the pet ends the break without a completion cheer. Settings → **Alerts and reminders** → **Movement break**
chooses off, 30, 60 or 90 minutes (default 60). Other pets use their own reaction art. See
[Break Buddy and meal animations](docs/adr/0040-break-buddy-and-meal-reminders.md) and
[the design record](docs/adr/0019-wellness-reminders.md).

<p>
  <img src="../docs/media/break-buddy.gif" width="160" alt="VPet jumping rope for Break Buddy">
  <img src="../docs/media/lunch.gif" width="160" alt="VPet eating alongside the lunch reminder">
  <img src="../docs/media/drinking.gif" width="160" alt="VPet drinking alongside the water reminder">
</p>

### Snooze

Right-click the pet (or the tray icon) → **Snooze**: 15 minutes, 30 minutes, 1 hour, until the
current turn finishes, or until tomorrow morning (6 AM). While snoozed there are no alert bubbles,
sounds, reminders or remarks; the attention badge still shows (with a small "z"), the animations keep
following your sessions, and the menu shows the time left with **Resume now**. When it ends, the
alerts that are still waiting show as one bubble. A restart clears a snooze. See
[the design record](docs/adr/0038-reminder-confirm-and-snooze.md).

## Daily recap

Right-click → **Recap** → **Today** and the pet sums up what your agents did today:
"Today: 38 turns across 3 projects · 4 tasks done · 2 approvals waited 10+ min · longest run 22 min".
Click the bubble for a card with turns per project, errors, approvals with the longest wait, the
longest run, and the tasks you finished today (and how many subtasks). A day with finished tasks and no agent work still has a recap. On weekdays the go-home reminder (default 4:45 PM) includes the summary too;
Settings → **Recap** turns that off.

**Recap** → **Last 7 days**, **This month** and **Last month** look further back: "Last 7 days: 182 turns across 4
projects · 12 tasks done · 5 active days". Their card has a bar per day for the week (or the active days and the
busiest day for a month), turns per project, the tasks finished, and how it compares with the 7 days or the month
before. On Fridays the go-home reminder adds the week, and on the month's last weekday the month so far.

Daily counters are kept for two weeks and month totals for 13 months in `recap.json` next to the preferences:
counts and project folder names only, never prompts, commands or paths. See the design records for
[the daily recap](docs/adr/0018-daily-recap.md) and [the weekly and monthly recaps](docs/adr/0072-weekly-and-monthly-recaps.md).

## Wandering

After about four quiet minutes the idle pet sometimes goes for a stroll: it walks or
crawls along the screen at its current height and stops short of the edge. A happy pet
trots instead, and a droopy one trudges. Once it reaches a left or right screen edge it
may climb up or down it, clinging to the edge, then step back into view. Any agent
activity, a drag or Recover position stops it where it is, and it never wanders off a
screen. Settings → **Wander** turns it off, so the pet stays where you put it; idle
animation Off keeps it still too. Native Wayland without layer-shell does not let an
application move its own window, so there the pet stays put. Preview the moves from Preview state
(`walk_*`, `trot_*`, `trudge_*`, `crawl_*`, `climb_*`); see
[the design record](docs/adr/0016-walking.md).

### Display server

The pet picks its display backend at start:

- On a Wayland compositor with wlr-layer-shell (KDE Plasma, Sway, Hyprland) it runs
  natively. The pet and its bubbles are layer-shell surfaces, so the app places them
  itself, so dragging, throwing, edge hiding and walking are available (dragging is
  tested; the others are still being verified), "Always on top" picks the top or bottom
  layer, and the pet keeps its size when screens with other scales
  come and go. Menus and dialogs are ordinary Wayland windows.
- Otherwise (GNOME, X11, no LayerShellQt in the build) it uses X11, or XWayland on a
  Wayland desktop. XWayland follows its live scale, so the pet keeps its size when a
  screen with a higher scale appears.

`AGENT_PET_PLATFORM=xcb` forces X11/XWayland. An explicit `QT_QPA_PLATFORM` is always
respected; `QT_QPA_PLATFORM=wayland AGENT_PET_LAYER_SHELL=1` forces the layer-shell
path. The release packages bundle only the X11 plugin, so they stay on X11/XWayland;
native Wayland is for builds against the system Qt (see
[the design record](docs/adr/0043-native-wayland-layer-shell.md)).

## Pets

VPet is the only bundled pet. Additional pets are distributed as `.agentpet` packs in the [gallery](https://github.com/WindyWin/agent-pet-gallery/releases) and installed through Settings → Pet → Import. The app is built for more. A pet is a folder of frames, a catalog, a
preview and its own art terms under `assets/`, and a rebuild picks up every such folder with no code
changes. Once two or more pets are installed, Settings → Pet → **Appearance** shows a tile per pet. The
chosen pet is saved and Settings offers **Restart now** to show it (running sessions are kept; closing Settings asks once more), and only its artwork is loaded. `--pet <id>` runs
another installed pet once without saving the choice. A pet that cannot load is skipped and VPet runs
instead. Import additional `.agentpet` packs from the gallery through Settings → Pet → Import and review
their artwork terms; Agent Pet then asks whether to use the new pet (or turn on the new plugin) now,
restarting once to show it, and says what the restart applied. The app tells a pet what is happening through named cues (a session needs you, a turn finished,
time for water), and each pet decides which of its animations answers each one. To make a pet, see
[the pet guide](docs/pets.md) and the design records for [pet packs](docs/adr/0028-pet-packs.md),
[cues](docs/adr/0029-cues.md) and [on-demand pets](docs/adr/0030-on-demand-pets.md), [Fat Cat](docs/adr/0036-fat-cat-pet.md), [Kuro and Yun](docs/adr/0037-drawn-pets.md), and [Whale Girl](docs/adr/0039-whale-girl-pet.md).

## Plugin packs

Plugin packs add animations to a pet without rebuilding the app: new states from their own PNG frames,
more ways to celebrate, snack or fidget, and, only when a pack declares it, replacements for the pet's own
animations. A pack is a folder of JSON and PNG files in the plugins folder (`~/.local/share/agent-pet/plugins/`
on Linux). Settings → **Plugins** lists each pack with its author, license and status, opens the folder, and
turns packs on or off for the next start. A pack that fails validation is left out with the reason shown,
and the pet starts without it. To make one, see [the plugin guide](docs/plugins.md) and its
[design record](docs/adr/0033-plugin-packs.md).

A pack can also react to events: `agent-pet emit --custom deploy_succeeded` from a script or CI job
makes the pet play the pack's animation and say its remark, and a pack can answer the agent's own events,
such as a finished turn. These reactions never change what the sessions show and give way to a session
that needs you; see [custom events](docs/events.md#custom-events) and its
[design record](docs/adr/0034-custom-events.md). The pet's own moments are rules in the same table, so a
pack can also answer the danger startle, the Konami code, a milestone, a subagent starting or the lunch reminder with its own art
([the pet's own triggers](docs/plugins.md#the-pets-own-triggers), [design record](docs/adr/0035-built-in-triggers-as-rules.md)).

## Language

The pet speaks English or Vietnamese (Tiếng Việt). By default it follows the system
language. Settings → General → **Language** picks one, and the switch happens right away,
without a restart. In Vietnamese the pet speaks as "em" and calls you "bạn". The
command line, the installer and these docs stay in English. To add or fix
translations, see [translations](docs/i18n.md).

## Arch Linux

Arch users can build the package with `makepkg -si` from `packaging/arch/` once a
release has attached its source tarball. The same `PKGBUILD` is planned for the AUR as
`agent-pet`, but it is not published there yet. It uses the system Qt and pacman owns
upgrades and removal. See [Arch Linux](docs/install.md#arch-linux).

## Updates

**Settings → General → Updates** offers daily release notifications, automatic downloads,
optional installation on the next normal launch, and fully automatic download and install when idle (the default).
Updates preserve settings and hooks. Linux restores the previous version if startup fails.
Windows setup installations download verified setup programs and upgrade automatically;
a failed Windows update may require manually rerunning Setup.
Development builds, portable Windows copies and the macOS app offer notifications and manual downloads.
While an update downloads, the Updates window shows one progress bar for the whole update
(with “file 2 of 5” when it comes in several parts) instead of restarting at 0% for each file.
See [update behavior and recovery](docs/install.md#update-notifications-and-automatic-updates).

Choose **Repair installation** to download a fresh, SHA-256-verified package of
this installed version, then **Restart and repair** to replace missing or damaged
package files. Linux also removes obsolete files from the installation. Settings,
hooks and saved sessions are preserved.
Repair waits for your restart even with automatic updates enabled. Managed Linux
and Windows release installations support repair; source builds and macOS use
manual reinstallation. The installed version must still have a verified release
package available online.

## Local events

The pet now accepts normalized local events, tracks concurrent sessions and
active tools, and selects the aggregate animation. `hook` and `emit` work without
a display. For a running pet, try:

```bash
printf '%s\n' '{"version":1,"provider":"claude","session_id":"demo","kind":"prompt"}' | ./build/agent-pet emit
```

See [the event protocol](docs/events.md) for all events, identity fallbacks,
ordering, limits, expiry, and command behavior. See [integration setup and coverage](docs/integrations.md) for raw Claude/Codex
hooks and preview/enable/inspect/disable commands.

## Out of quota

When a Claude Code or OpenCode turn stops because the usage limit or the credits ran
out, the pet takes to bed with a thermometer and a cough, and a bubble says **Usage
limit reached** or **Out of credits**. Both stay until that session works again: your
next prompt, or the agent resuming on its own. OpenCode retries a rate limit by itself,
so the pet shows the limit as soon as OpenCode has to wait 30 seconds or more for the
next try, and gets up again if that try succeeds. Requests that need your answer still
show first. Other provider failures, such as an overloaded API or a rejected API key,
raise a short **Turn failed** reaction and then let the pet rest, instead of leaving it
thinking. Codex has no hook for this, so its limits are not shown.

Pets set up with an earlier version show the Claude integration as **Partial** in
Settings; click **Update** to add the new hook, then restart Claude Code.

```bash
printf '%s\n' '{"version":1,"provider":"claude","session_id":"a1b2c3","kind":"turn_failed","reason":"limit","project_path":"/projects/demo"}' | ./build/agent-pet emit
```

## Alerts and running sessions

Approval/input requests, quota stops and tool errors raise a one-line toast beside the pet,
for example `● Needs approval  abc-web  +2  Open  ×`. Hover it for the
provider, short session ID and full project path. When several projects share a
folder name, the parent folder is added. Click the toast or **Open** to bring
the agent's terminal or editor forward; **×** dismisses it; **+N** opens the
session list. Repeated alerts from the same session and reason are counted
(`×2`). A new request that outranks the shown alert takes its place. Reply in
the agent's own terminal or editor; Agent Pet never answers a request.

To keep the toast quiet: tool errors fade after 10 seconds and finished turns
after 6 (only requests wait for you); no toast appears for a session whose
window is already active; and Settings → Show bubbles chooses between requests
only, requests and errors (default), or finished turns too. The pet animates
every event regardless.

Click outside the pet's touch regions (or right-click → Running sessions…) for a small list of observed
sessions, most urgent first: project, status (Needs approval, Working,
Thinking, Idle · 3 min…), provider, short ID and host. Subagents fold into
their parent. Click a row to go to that session.

"Go to session" uses identifiers the hook records from its environment: Konsole
switches to the session's tab over D-Bus, tmux selects the pane, herdr runs
`herdr tab focus` and `herdr agent focus`, and on X11/XWayland the window that
owns the agent's parent processes is activated (VS Code windows are told apart
by the project name in their title). Detached Herdr sessions are matched to
their attached terminal clients. On KDE Plasma 6, KWin scripting also raises
native Wayland windows; other Wayland compositors are not supported. Open keeps
the alert visible if it cannot raise a window, and its tooltip says whether the
tab or pane could not be selected, the window was not found, or this desktop cannot
raise windows at all. Sessions that
started before this version appear without a host until their next event.

On Windows the hook also records the console window the agent runs in, and Open raises
it (Windows Terminal, including PowerShell or Command Prompt windows handed off to it, or
a classic console window). When no console window is found, it falls back to the window
that owns the agent's parent processes. tmux and herdr are not used on Windows.

An orange badge stays on the pet while any observed session waits for approval
or input. Dismissing its alert, opening the session, or switching to its window
marks the request as seen: the pet stops looking urgent and calms down, the badge
turns grey and the session list says "seen", but the badge stays until you answer.
A new request turns it orange again. The badge clears on that session's next
prompt, tool start, interruption, stop or end. Right-click → Mute alerts hides
bubbles (the badge remains). Settings also offer an optional sound for new
alerts and show each integration's status with Enable/Disable (or Update, for a
partial setup) buttons that merge only Agent Pet's hook entries. Closing settings keeps monitoring; Quit
stops it. Alerts live only in memory and are not replayed after restart.

```bash
printf '%s\n' '{"version":1,"provider":"claude","session_id":"a1b2c3","kind":"attention","reason":"approval","project_path":"/projects/demo"}' | ./build/agent-pet emit
```

## Agent conversations

Answer an agent's question or send a follow-up from the pet. Off by default, since it shares message text between
an agent and the pet (on this machine only). Turn it on under **Settings → Agents → Agent conversations**; it takes
effect at once. The same page registers the Claude Code conversation hooks (restart Claude Code afterwards). While it
is on, the pet runs the packaged OpenCode bridge, and the Codex bridge off Windows, itself; they need Node 20 or newer on `PATH`. Details:
[docs/interactions.md](docs/interactions.md) and [ADR 0051](docs/adr/0051-interactions-in-install-packs.md).

## Provider setup

Preview the exact configuration before enabling either integration:

```bash
./build/agent-pet integration preview --provider claude
./build/agent-pet integration enable --provider claude
./build/agent-pet integration inspect --provider claude
./build/agent-pet integration disable --provider claude
```

Use `--provider codex` for Codex. Register from a permanent executable location.
Review new Codex hooks in `/hooks`; restart the client and submit a fresh turn to
verify setup. Use `--config /tmp/pet-test/settings.json` for disposable setup tests.
See [supported mappings and pending live acceptance](docs/integrations.md).

## Package and verify

Release users should follow [docs/install.md](docs/install.md) (install, integration
setup, upgrade, troubleshooting and removal). To build the package yourself,
Python 3, `qmake6` (or `QMAKE=/path/to/qmake`), `ldd` and `patchelf` are needed:

```bash
python3 scripts/package.py
./dist/agent-pet-0.6.0-linux-x86_64/bin/agent-pet --smoke-test
```

The output is `dist/agent-pet-VERSION-linux-ARCH/` and the matching `.tar.gz`,
with `install.sh`, `uninstall.sh`, the desktop launcher and icon, notices and a
runtime library manifest. The version comes from `project()` in CMakeLists.txt;
`-DAGENT_PET_REVISION=<commit>` records the source revision shown by
`agent-pet --version` and About. Output directories must be new.

Packaging also writes the versioned `-app.tar.gz` and `-components.json` beside
the full archive. Runtime and artwork archives go into `blobs/`, named by their
archive SHA-256, and are uploaded only if the shared release lacks them.
Each PNG sequence directory becomes a separate resource pack with a stable name
based on its path. Adding or editing a sequence only replaces that pack and the
small catalog; other sequences and the runtime are reused when their installed
files still match. Editing animation timing alone only changes the catalog.

`share/agent-pet/artwork.rcc` is the pet index (each pet's metadata, catalog, preview and pack
list), and `share/agent-pet/artwork-<sequence-hash>.rcc` contains each sequence's frames.
Local builds load the same files from `build/`. Component manifest format 3
supports shared URLs; the updater also accepts legacy formats 1 and 2.
Older updaters fall back to the full archive for the first upgrade to this layout.
First installs still download all artwork. Keep the full archive for first
installs and older updaters. CI uploads the full archive and app component for
each release, while reusing unchanged shared runtime and artwork blobs.

Two checks exercise the package without a display:

```bash
python3 scripts/check_isolated.py dist/agent-pet-0.6.0-linux-x86_64
python3 scripts/check_install.py dist/agent-pet-0.6.0-linux-x86_64.tar.gz
```

`check_isolated.py` (bubblewrap, user namespaces) mounts only the package and
host glibc/loader, then runs the smoke test, both hook commands and integration
setup. `check_install.py` installs into a path with spaces under a throwaway
HOME, enables both integrations next to an unrelated hook, upgrades in place and
uninstalls, checking that settings survive upgrades and only Agent Pet's hook
entries are removed. The smoke test verifies idle/thinking, control changes and
15-second recovery, then plays shutdown; it does not replace the desktop
interaction checklist in [ADR 0008](docs/adr/0008-window-behavior.md#manual-acceptance-checklist).
The XWayland drag test runs separately because it moves the real pointer:

```bash
QT_QPA_PLATFORM=xcb ./build/desktop-tests
```

Run it only when the desktop is free. Native X11 and broader manual acceptance
evidence remain open.

The macOS app is packaged on a Mac with Qt's `macdeployqt` (found through
`qmake`), `codesign`, `ditto`, `otool`, `lipo`, `sips` and `iconutil`:

```bash
QMAKE=/path/to/qmake python3 scripts/package_macos.py --universal
```

It writes `dist/agent-pet-VERSION-macos-universal.zip` containing `Agent Pet.app`
(signed ad hoc, not notarized) and `INSTALL.txt`. Before zipping it checks that every
binary loads only bundled or system libraries and has both architectures, and runs
`--version` and `--check-update-runtime` from the bundle. Optional `--dmg` also builds
a disk image, mounts it read-only and checks its contents, signature and version.

The Windows release is packaged from a Visual Studio developer prompt with Qt's
`windeployqt` (found through `qmake`) and Inno Setup 6:

```powershell
$env:QMAKE = "C:\Qt\6.5.3\msvc2019_64\bin\qmake.exe"; python scripts/package_windows.py --smoke-test
python scripts/check_install_windows.py dist\agent-pet-VERSION-windows-x86_64-setup.exe
```

It writes the per-user setup program `dist/agent-pet-VERSION-windows-x86_64-setup.exe`
(both executables, artwork, Qt, the Visual C++ runtime, notices and `INSTALL.txt`), after running `--version`,
`--check-update-runtime` and the smoke test with only Windows on `PATH`. The install check
installs into a folder with spaces against throwaway Claude Code and Codex
configurations, runs each registered hook the way its agent does, upgrades and
uninstalls. Optional `--portable-zip` also builds a portable ZIP for local use.

CI ([.github/workflows/release.yml](../.github/workflows/release.yml)) runs all of
the above from a clean checkout on Ubuntu 22.04, macOS 15 and Windows Server 2022 with
Qt 6.5.3. Pull requests build and test, and package only when they touch packaging,
install or update code; every push to `main` packages and keeps the packages as
artifacts. A `v*` tag ([publish.yml](../.github/workflows/publish.yml)) publishes the
packages of its commit without building again. Version releases contain the Linux full tarball, app component and manifest,
macOS ZIP, Windows Setup, and source archives. The ZIP and Setup are the assets
existing macOS and Windows clients expect. Redundant DMG and Windows ZIP uploads
are omitted. The tag attaches these files to a draft GitHub release, with
an English/Vietnamese download table and verified nonempty download links.

Linux format 3 manifests pin runtime and artwork component archives by SHA-256
under the long-lived `release-blobs` prerelease (never latest). Identical content
is uploaded once, including across app versions. The release-specific Qt source
notice travels in the app component, retaining its installed path. Older clients
reject format 3 and use the retained full Linux tarball. CI checks installer
upgrades from the previous two stable releases.

Run `python3 scripts/release_blobs.py prune --keep 3` to inspect retention. The
manual **Prune shared release components** workflow defaults to this dry run;
explicit `--apply` deletes only unreferenced blobs older than 14 days. It retains
the last N stable releases plus all draft/prerelease manifests, verifies their
digests, and aborts on incomplete metadata. Publication and pruning share a CI
concurrency group. A warning starts at 900 assets; publishing beyond 1000 fails.
Keep at least two stable releases and seven days of grace. Historical full
packages remain available even after their shared components are pruned.
The optional source/artwork split for AUR is deferred; source archives are unchanged.

### CI commit rules

- Use `docs: ...` or `docs(scope): ...` for documentation-only commits. On a push
  to `main`, a head commit message starting with `docs` skips all three platform
  build/test/package jobs. GitHub may still show a workflow run with skipped jobs.
- The rule checks the pushed head commit. For a squash merge, keep the `docs`
  prefix in its commit title; a default `Merge pull request ...` title does not
  match. Use the prefix only when the whole push is documentation-only.
- Documentation-only pull requests already skip builds by changed paths;
  bundled notices and licenses still trigger PR builds. Use a non-`docs` title
  for changes that affect the shipped app or build, including CI configuration.
- Version tags and **Run workflow** still build, even on a `docs` commit. A docs
  push does not cancel an already running code build. Existing `release/*`
  branch/merge skips remain in place; the version tag builds the release.

## Artwork and publishing

Qt is used under LGPLv3 with shared libraries. About includes its license texts
and library replacement instructions; release bundles include exact source links,
and official releases attach the matching Qt source archives. See
[Qt release licensing](docs/qt-licensing.md) for packaging and custom Qt builds.

Additional pets and their individual artwork terms live in the [gallery](https://github.com/WindyWin/agent-pet-gallery). The rest of this section is about VPet's art.

Artwork credit: **VUP-Simulator team**, via [LorisYounger/VPet](https://github.com/LorisYounger/VPet). See [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md) and the [upstream artwork terms](licenses/VPET-ARTWORK-TERMS.md).

The upstream terms require source attribution and a link for noncommercial use and require the authorization information to accompany distributions. They list extra conditions for commercial use, including contacting the rights holder. Git itself adds no license and does not change those terms. A public repository containing these sprites is a distribution, so keep the notices and this credit in the repository. If the app shows the sprites to users, carry the credit into its About screen and release package as well.

Agent Pet's original application code is released under the [Apache License 2.0](LICENSE) (see also [NOTICE](NOTICE)). It does not cover the bundled artwork, the icon cropped from it, or anything under `licenses/`: the artwork keeps its separate upstream terms. The upstream VPet Apache-2.0 license copied in `licenses/` covers VPet's code only; neither it nor Agent Pet's license grants rights to the sprites.

## Herdr plugin

The [herdr-agent-pet plugin](https://github.com/WindyWin/herdr-agent-pet) starts
Agent Pet with the Herdr server and provides an **Install or update Agent Pet**
action. Install it with `herdr plugin install WindyWin/herdr-agent-pet` on Linux
x86_64 or macOS with Herdr 0.7.5 or newer. Linux uses the release package's
installer; macOS copies the app bundle. The startup flow clears the pane identity,
so it cannot provide Herdr **Open** navigation. See the
[installation guide](docs/install.md#herdr-plugin) and [decision record](docs/adr/0045-herdr-plugin.md).

## ZIP import build dependency

Pack import links zlib on every platform. Install `zlib1g-dev` on Debian/Ubuntu
(`zlib` on Arch); macOS uses the SDK's zlib. With MSVC, install
`vcpkg install zlib:x64-windows-static-md` and configure CMake with
`-DCMAKE_TOOLCHAIN_FILE=<vcpkg>/scripts/buildsystems/vcpkg.cmake`
`-DVCPKG_TARGET_TRIPLET=x64-windows-static-md`. This links zlib statically while
using the same dynamic C runtime as Qt. Portable core builds also require zlib.

See [pet import and authoring](docs/pets.md#importing-and-removing-packs) for
`.agentpet` packaging, headless commands and restart behavior.

### Convert workshop pets

`scripts/convert_vpet_mod.py` converts a local VPet-Simulator workshop pet to a
validated `.agentpet` archive, with a report of artwork mappings and fallbacks.
Bring the original artwork terms and credit; see [the conversion guide](docs/pets.md#convert-a-vpet-workshop-mod).

### Browse pack sources

Settings → Pet or Plugins → **Browse pack sources…** discovers packs from the official
gallery or explicitly added third-party HTTPS catalogs. Refresh, preview, install,
update and remove packs; review terms before every install. Downloads are checked
against catalog sizes and SHA-256; failed refreshes retain an offline catalog.
See [pack sources](docs/pack-sources.md) ([Tiếng Việt](docs/pack-sources.vi.md)) for
direct URL installation, trust warnings and publishing your own source.

VPet workshop mods can be imported without Python from **Settings → Pet → Pack maintenance → Import
VPet mod…** or `agent-pet import --vpet-mod <folder-or-zip> --id my-pet --terms
<licence.txt>` (`agent-pet-cli.exe` on Windows). Bring your own mod and licence;
review the conversion report and accept its terms before installing. Local Steam
workshop discovery never downloads content. See [the pet guide](docs/pets.md#convert-a-vpet-workshop-mod).
