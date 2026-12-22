# 0070. End sessions whose agent exited, and show when each agent was last heard

- Status: Accepted
- Date: 2026-12-22

## Context

Antigravity has no hook for a session closing ([integrations](../integrations.md#opencode-and-antigravity-experimental)),
so a closed Antigravity session stayed in the list, and could keep the pet in its working or waiting state, until it
expired after 30 minutes without events (`Sessions::expiryMs`). Claude Code and Codex send `SessionEnd`, but a client
that is killed or crashes sends nothing and lingers the same way.

The pet already knows how to tell whether a session's agent is still running: the hook records the ancestor process
ids it found with the host (`host_pids`), and a restart keeps only sessions whose agent process is verified alive by
`platform::sessionProcessIdentity` (process name, plus boot id and start time on Linux, start time on Windows, so a
reused pid is not mistaken for the agent). That check only ran when the pet started.

Separately, after enabling an integration in **Settings → Agents** nothing said whether its hooks actually reach the
pet. "Enabled" means the config file has the hooks, not that the client loaded them; the usual cause is a client that
was not restarted.

## Decision

- `ProcessWatch` (`src/sessions/process_watch.*`, Qt Core only) looks at most once a minute, from `Monitor::update`,
  at every session that has host pids, using the same identity a restart uses (`sessionIdentity` in
  `ipc/session_store`). The first identity seen for a set of pids is remembered. When the same pids later give no
  identity, or a different one, on **two looks in a row**, the session ends through `Sessions::end`, which removes it
  as `session_end` does: its alerts go and only an event newer than its last one brings it back. The checkpoint is
  saved.
- A session that was never verified (no host found, so no pids; an agent name the platform cannot match; macOS, whose
  identity check is not implemented) is never ended this way and still expires as before. Two looks make a single
  misread harmless. New pids (the client started again on the same session) are looked at afresh, never counted as a
  miss.
- OpenCode is not watched: OpenCode 2 reports sessions closing itself (presence), and one OpenCode server process
  outlives many sessions, so a live server says nothing about one session.
- `platform::agentProcessNames` gives the names an agent runs under. Every provider's is its id, except Antigravity,
  whose CLI is `agy`; "antigravity" stays matched as before. The Antigravity editor runs many conversations in one
  process, so its sessions end early only when that process itself exits; otherwise they expire as before.
- `Sessions` remembers, per provider and in memory only, when it last received an event, accepted or not (a repeat
  still proves the hooks arrive). It is not in the checkpoint. **Settings → Agents** shows it under a provider whose
  hooks are installed: "Last event received 3 minutes ago.", or, with none since the pet started, "No events received
  since Agent Pet started. If you just enabled it, restart the client." The line refreshes every 30 seconds while
  Settings is open. `PetWindow::lastHeard` is set by the `Monitor`; without one (preview, tests) the line is hidden.

## Consequences

A closed Antigravity CLI session, and a killed Claude Code or Codex, leaves the list one to two minutes after its
process exits instead of 30 minutes. Each look reads a few `/proc` files, or opens a process handle on Windows, per
watched session: negligible at one look a minute. A session started before its terminal was recognized has no pids
and keeps only expiry.

## Validation

### Unit tests — 2026-12-22

Added `event-tests` `processWatchEndsSessionsWhoseAgentExited` (verified-only, two-miss rule, pid reuse, a restarted
client's new pids, OpenCode and pid-less sessions untouched, ended sessions revived only by newer events),
`lastHeardCountsEveryEventInMemoryOnly`, and the native `antigravityCliProcessIsVerified` (a child copied as `agy` is
verified, and not after it exits; Linux and Windows); `prototype-tests` `monitorEndsSessionsWhoseAgentExited` and
`settingsSayWhenAnAgentWasLastHeard`. They were written in a cloud container without Qt and run in CI (Qt 6.5+ on
Linux, macOS and Windows); see the pull request for the result.

Open: the `agy` process name comes from Antigravity's install documentation (the CLI command is `agy`) and is not
verified against a live install; Antigravity is not installed on the development host. Whether the hook's ancestors
reach the `agy` process, rather than a wrapper, needs a live check on Linux and Windows.
