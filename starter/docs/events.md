# Local events (M3, protocol version 1)

The desktop monitors normalized events for the current user. M3 supplies the
transport and state engine. M4 adds [provider adapters and integration setup](integrations.md).
`hook` accepts raw provider payloads; `emit` accepts this normalized protocol.

## Envelope

One UTF-8 JSON object per Unix datagram, at most 8192 bytes:

```json
{"version":1,"provider":"claude","session_id":"example","event_id":"delivery-1","kind":"tool_start","timestamp_ms":1791072000000,"tool_id":"call-1","activity":"reading","project_path":"/projects/example","parent_id":"parent"}
```

Required fields: `version` (integer 1), `provider` (`claude`, `codex`, `opencode` or `antigravity`; `custom` for a
[custom event](#custom-events)),
`session_id`, `event_id`, `kind`, and positive integer Unix `timestamp_ms`.
Optional fields: `tool_id`, `parent_id`, `project_path`, `activity`, `reason`,
`risky`, `waiting`, `name` (custom events only), and the host fields below.
`tool_start` and `tool_end` require `tool_id`; `activity` is the class of the
tool that started (for a shell tool, of its command line, judged inside the hook): `executing`, `editing`, `delegating`, `browsing`, `searching`,
`working` or `reading` (default `working`, which is also what an unknown or MCP
tool sends). The wire carries only the class, never the tool name.
`reason` is allowed on `attention`, as `approval` or `input`
(without it alerts say "Needs attention"), and on `turn_failed`, as `limit` (the
provider's usage or rate limit) or `billing` (out of credits). `turn_failed` never
carries `tool_id`. `risky` is a boolean allowed only
on `tool_start`: the hook found a destructive shell command (see
[adapter policy](integrations.md#adapter-policy)), and the pet looks startled.
`waiting` is a boolean allowed only as `true` on `turn_finished`: background work
is still running. These flags, version and timestamp are the non-string fields.
Strings are limited to 256 UTF-16 units, except project paths
(2048); control characters and unknown fields are rejected. No prompt, tool
arguments, output, or raw provider payload is retained or transmitted; `risky` is
a one-bit judgment made inside the hook.

Kinds: `session_start`, `prompt`, `tool_start`, `tool_end`, `attention`, `error`,
`turn_finished`, `turn_failed`, `interrupt`, `session_end`, and [`custom`](#custom-events). A finished turn indicates only that
it stopped; it says nothing about success or test results. A failed turn ended on a
provider error; with a `limit` or `billing` reason the provider is out of quota. A
`prompt` opens a turn: the pet plays one getting-ready beat before settling into its
activity states (a pet without art for it plays its arrival instead).

Adapters must preserve stable provider session/tool/event IDs when supplied.
Never invent a common session ID for unidentified callbacks: drop events without
a session ID and tool events without a correlatable tool ID. Parent identity is
optional and is scoped to the same provider. If an event ID is unavailable, the
command generates a UUID per invocation. This cannot deduplicate independently
retried invocations; adapters should supply a stable delivery ID when possible.
Missing timestamps are stamped at callback receipt. These fallback policies do
not infer provider coverage; see the M4 mapping and acceptance record.

### Custom events

A script, build or CI job can tell the pet that something happened with a `custom` event. It is
still protocol version 1 and an ordinary datagram under the same limits. An older pet drops the
unknown kind without a word: `emit` only knows that the datagram was delivered, as for any event.
The hook never sends custom events.

```bash
agent-pet emit --custom deploy_succeeded
printf '%s\n' '{"version":1,"provider":"custom","session_id":"ci","kind":"custom","name":"tests_failed"}' | agent-pet emit
```

`--custom NAME` builds the event (session `emit`) without reading input. A custom event has the
provider `custom` (and only custom events do), the required `name`, `[a-z0-9_-]{1,64}`, and the
identity every event has: `session_id` (who sent it, free text such as `ci`), `event_id` and
`timestamp_ms`. `tool_id`, `parent_id`, `project_path`, `activity`, `reason`, `risky`, `waiting` and
the host fields are rejected. No payload travels with it.

A custom event is a **reaction, not session state**. It never reaches `Sessions`: it creates no
session, row, alert or badge, does not change the aggregate state, the recap or the wellness
timers, and has no effect unless an enabled [plugin pack](plugins.md#eventsjson) has a rule for its
name. Then the pet plays the rule's state and/or says its remark as a Surprise
([policy table](adr/0031-behavior-runtime.md)): it is kept away while a session needs the user,
is out of quota or just failed, while the pet is held or hidden, and while another surprise
plays, and then it is dropped. It is never queued, so a burst cannot build a backlog.

A noisy script cannot keep the pet reacting: after a reaction plays, its name rests for the rule's
`cooldown_ms` (10 s by default), at most 12 reactions play a minute in all, and an event whose
`timestamp_ms` is more than a minute from the pet's clock is ignored. A reaction that was held
off does not start the rest. Event IDs are not tracked for custom events, since repeating one is
harmless.

### Host fields

`hook` adds where the agent runs, so the pet can bring it forward. These are
identifiers from the hook's environment and `/proc`, never titles or content:

| Field | Value |
| --- | --- |
| `host` | `konsole`, `herdr`, `tmux`, `vscode` or `terminal` (innermost multiplexer wins) |
| `host_pids` | Up to 16 ancestor process IDs, nearest first, comma-separated |
| `host_window` | Decimal native window: `$WINDOWID` when the terminal exports it (X11), never for `vscode`; on Windows the agent's console window (HWND) |
| `host_target` | Konsole `service\|/Windows/N\|/Sessions/M`; herdr `tab\|pane\|socket`; tmux `socket\|%pane` |

Programs started from a terminal inherit its variables: VS Code launched from a
herdr pane gives its own terminals that pane's `HERDR_PANE_ID`. So herdr, tmux
and Konsole variables count only when that program is one of the hook's
ancestors (by `/proc/<pid>/comm`), and are taken as they are only when the
ancestry cannot be read.

Values are validated again before use and passed to D-Bus or to `tmux`/`herdr`
as separate arguments, never through a shell. Accepted `host` values are those of
the host registry (`src/hosts/registry.cpp`); older pets reject IDs they do not know.
The pet converts these fields into its internal host descriptor; see
[session focus](adr/0017-session-focus.md).

## Commands and transport

Start `agent-pet`, then send a development event:

```bash
printf '%s\n' '{"version":1,"provider":"claude","session_id":"demo","kind":"prompt","project_path":"/projects/demo"}' | ./build/agent-pet emit
printf '%s\n' '{"session_id":"demo","hook_event_name":"PermissionRequest"}' | ./build/agent-pet hook --provider claude
```

Both commands read stdin through EOF. `emit` fills missing IDs/timestamps;
`hook` creates a sanitized envelope using the provider adapter. Raw hook input
is capped at 1 MiB; normalized emit input and outgoing datagrams at 8 KiB.
`hook` always returns zero, with no stdout or stderr, including malformed input,
a closed monitor or a full queue. `emit` returns nonzero with stderr on rejection
or failed delivery. Successful delivery means the kernel accepted the datagram;
it is not an acknowledgement that the state engine accepted the timestamp.
No GUI application or display connection is created by either command.

The stdin deadline is 150 ms. Sending is a single nonblocking syscall, with no
retry. The test budget is under 1 second per callback including process startup;
OS scheduling and process loading prevent a hard real-time wall-clock guarantee.
An unresponsive monitor drops events once its bounded kernel queue fills.

The endpoint is `$XDG_RUNTIME_DIR/agent-pet-<uid>/events.sock`. When XDG_RUNTIME_DIR
is unset it falls back to `/tmp/agent-pet-<uid>/events.sock` on Linux and, on macOS,
to the per-user temporary directory (`getconf DARWIN_USER_TEMP_DIR`). Sender and
desktop must share that environment. macOS limits local datagrams to 2 KiB by
default, so both ends raise their socket buffers to carry 8 KiB events. The directory must be owned by the current UID
with mode 0700 and must not be a symlink. The socket is mode 0600. A nonblocking
file lock prevents competing monitors and permits stale socket recovery after a
crash. The persistent lock file is intentionally not unlinked. This channel trusts
processes running as the same user. Each GUI notification drains at most 64
messages; oversized datagrams and invalid envelopes are dropped.

### Todo control messages

`agent-pet todo` writes the list files itself and then tells a running pet on the same endpoint:
`{"todo":"open"}` toggles the panel and `{"todo":"reload"}` reads the files again. An open may name one list's
slug (`{"todo":"open","list":"api"}`), which opens or closes the panel on that list; a pet from before it ignores
the field and toggles the panel. They are not events of
protocol v1, carry no task text, and an older pet drops them as invalid events.

## State and ordering

- Session keys are `(provider, session_id)`; children and identical IDs from
  different providers have independent state. Any non-end event can create a
  record after a missed start. Start on an existing record refreshes metadata.
- Tool IDs are tracked independently. A turn's tools share one activity class,
  the most active in flight: executing > editing > delegating > browsing >
  searching > working > reading, so a turn running commands and reading files
  shows as executing. Finishing the last tool holds its activity for 4 s, then
  resumes thinking, so short back-to-back tool calls show as one work stretch
  instead of a flicker the animation never reaches. Prompt begins a new turn and clears old tools. Attention persists through alert dismissal and the completion of unrelated
  tools. The tool awaiting an answer (the attention event's tool, or for Codex
  permission requests, which carry none, the tools already started) completing
  (or, when none had started, the first tool to complete) means it was approved: attention clears to the remaining activity. A rejection
  emits no callback; prompt, tool-start, interruption, completion or end resolves it. An error while
  waiting does not clear attention.
- Duplicate event IDs are ignored within the bounded deduplication window. Older
  timestamps are ignored for the entire session, including late tool callbacks;
  equal timestamps use receiver order, except tool callbacks cannot overwrite a
  just-finished turn. Adapters should use source timestamps when
  available. No distributed ordering can be reconstructed from missing metadata.
  A dropped late completion can leave a tool recorded until prompt/stop/expiry.
- Session end removes the record and alerts and retains a bounded timestamp
  tombstone. A strictly newer event may observe that identity again. Events more
  than 60 seconds in the future or 30 minutes in the past are rejected.
- Errors with a tool ID remove the failed tool. Errors react for up to 4 seconds
  then resume the remaining activity; finished
  turns react for up to 4 seconds then become idle. The animation's own one-shot
  may finish sooner. Interrupt clears tools and becomes idle, never finished; later
  tool callbacks and errors from the interrupted turn are ignored until the next prompt.
- A failed turn clears tools and attention. With a `limit` or `billing` reason the
  session is `exhausted`, with no timer: a prompt, tool start, finished turn,
  interrupt, end or expiry leaves it, while tool ends, errors and attention do not
  (attention shows over it, and a later failure of the same session replaces the
  reason). Late tool callbacks are still accepted, because Claude can resume a
  quota-stopped turn on its own without a new prompt. Without a reason, the failure
  reacts as an error for up to 4 seconds and then becomes idle.
- After 30 minutes without an accepted event, records and their alerts expire.
  This is memory reclamation, not evidence of success or disconnection. Fresh
  events can recreate a record. No records or alerts are persisted or replayed
  after application restart.

Limits: 256 sessions, 128 simultaneous tools per session, 4096 recent event IDs,
256 end/expiry tombstones, 64 pending alerts. New sessions/tools at capacity are
dropped until space is available; oldest event IDs/tombstones are evicted.

Aggregate animation priority is attention > exhausted > error > turn-finished > executing >
editing > delegating > browsing > searching > working > reading > thinking > attention-seen > waiting > idle > inactive.
A request the user has seen but not answered (see Alert presentation) aggregates as `attention-seen`
instead of `attention`. Exhausted plays `out_of_quota`, the pet sick in bed. No observed sessions means idle. The
aggregate feeds playback, including the state restored after dragging. Preview
is most useful without an active event stream; monitoring takes precedence once
fresh events have been observed.

The pending queue aggregates alerts by session and reason, saturating counts at
1,000,000. At capacity the oldest alert is evicted. Selection sorts attention,
then exhausted, then error, then finished, with FIFO ordering within each priority. Dismissal
removes the alert only, and never clears session attention; dismissing a request marks it seen. Resolving attention,
ending a session or expiry clears its relevant alerts.

## Alert presentation

`AlertQueue` (`src/sessions/alerts.h`) is a cursor over the pending queue and
holds no alert data. It shows the highest-priority alert and switches only when
a newly raised or re-raised alert outranks the one shown. Dismiss hides the
shown alert and moves to the one after it. Labels are `project · provider ·
short ID`: the project is the path's last component (with its parent folder
appended when another pending alert has the same name for a different path, or
"Unknown project"); the short ID is the shortest prefix of at least four
characters not shared with another pending session of the same provider.
Aggregated repeats show `(×N)`. The badge counts sessions whose state is
attention, so dismissal never clears it.

A request is **seen** (ADR 0063) when its bubble is dismissed, when its session is brought
forward, or when its window is the active one: on arrival, or when the user switches to it
(checked about once a second while an unseen request has a host window). A seen request stays
open and keeps its badge, but the badge turns grey once every open request is seen, the session
list says "· seen", and the pet shows `attention-seen` (idle by default) below any session at
work. The same request reported again while seen (Claude Code's second notification without a
tool, or the same tool) neither re-raises it nor brings the bubble back; an attention event for
another tool, or after the request resolved, is a new, unseen request. The flag is kept in the
session checkpoint (version 2; a version 1 checkpoint restores its requests unseen). Mute hides the bubble only; sound is a
system beep when a shown alert is raised or re-raised while not muted.

Finished-turn alerts expire 6 seconds after they are raised and error alerts
after 10 seconds; attention alerts stay until resolved, and exhausted alerts ("Usage
limit reached", "Out of credits") until the session leaves that state. A failed turn
without a quota reason raises an error alert titled "Turn failed". The `bubbles`
preference (0 requests only, 1 requests and errors, which include quota stops, default, 2 everything)
filters which alerts reach the toast. A newly raised alert whose session window
is the active X11 window is dismissed on arrival (a request is marked seen). Bringing a session forward
from the toast or the session list dismisses that session's alerts and marks its request seen; attention
itself remains until the session resolves it.

`sessionRows()` builds the running-sessions list from session records:
subagents fold into their parent (whose status shows the busiest child), and
rows sort attention, exhausted, error, executing, editing, delegating, browsing, searching, working, reading, thinking, waiting, finished, idle, stopped,
then most recently seen first.

### Background waiting

A `turn_finished` carrying `waiting: true` clears tools and enters `waiting` with
no reaction timer, alert, badge, celebration or recap turn. The prompt timestamp
survives; the final plain finish counts once, including time spent waiting.
While waiting, input attention (including Claude `idle_prompt` and
`elicitation_dialog`) is ignored. Approval and reasonless attention still show.
Prompt, tool start, interrupt, turn failure and session end follow their usual
rules. Unmatched tool ends and errors keep waiting; another waiting finish keeps
waiting, and a plain finish gives the normal finished reaction.
The existing 30-minute session expiry still applies. Checkpoints preserve waiting
and its start time. The session list shows **Waiting** in indigo (`#4c6ef5`), and
the pet uses its idle animation, including ambient fidgets and wander when enabled.
Bubble-blowing now plays once for the go-home reminder (default 16:45 on weekdays).

## Verification

`ctest --test-dir build --output-on-failure` runs deterministic replay from
`tests/fixtures/concurrent.json`, ordering/duplicate/expiry/restart tests,
attention/error/dismissal tests, bounds and schema checks, and subprocess/socket
checks. Tests cover no display, absent monitor, stalled stdin, oversized input,
full receive queue, competing receivers, endpoint permissions and restart.
They require permission to bind a Unix socket. Existing animation and settings
tests run alongside these checks.
