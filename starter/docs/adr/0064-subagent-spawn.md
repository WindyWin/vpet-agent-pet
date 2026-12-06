# 0064. Subagent spawn moment

- Status: Accepted
- Date: 2026-12-06

## Context

A subagent's start reaches the pet as a `prompt` event with a `parent_id` (Claude's `SubagentStart`, ADR 0017's
session model). Until now that had two odd effects. `Monitor::apply` treated it as a new turn and replayed the
getting-ready beat (ADR 0053) for every subagent, and it counted as the user typing, which restarts the wellness
timers. The only visible sign of delegation was the `delegating` state, which a subagent's first tool call
outranks within a moment, and Doro draws it as plain work.

A pet that wants to show "I just split off a helper" has no cue to attach art to.

## Decision

- **A new reaction cue and trigger, `subagent-start`**, answered like the danger startle (ADR 0035): the pet's own rule
  draws from the pool its catalog maps to the cue, and a plugin pack's `events.json` can add rules for the trigger.
  It is a Surprise-class one-shot from the `eggs` source: it plays now or never, and Urgent activity
  (attention, exhausted, error) and a held, hidden or muted pet keep it away. It is raised even when the easter eggs
  setting is off, because it is a lifecycle moment, not a joke.
- **A subagent's start no longer opens a turn.** It does not submit `turn-start`, and it does not count as the user
  being present. A pet with no art for the cue plays nothing and keeps showing the session's activity.
- **The moment is one clip with its own way back.** The art starts from the pose of the work loop, shows the split,
  and returns to the same pose before it ends, so when the runtime resumes the session's activity there is nothing
  to undo. Several subagents starting together share the one identity (`eggs`, `subagent-start`), so it plays once.
- **No moment for a subagent's end.** The spawn already returned to work; a merge on `SubagentStop` would undo
  something the viewer no longer sees. `SubagentStop` stays a plain session end.
- VPet draws nothing for it, so its behavior only changes by no longer replaying the beat.

## Consequences

- One more entry in `cues.json` (reaction) and `triggers.json` (surprise); the vocabulary grows by one cue.
- `Monitor::apply` separates a subagent's prompt (`parent` set) from a user's.
- An agent rule on `prompt` in a plugin pack still matches a subagent's start, as before; `subagent-start` is the
  precise trigger.
- Codex subagents are not covered: its bridge reports them as sessions of their own (`isSubAgent` in
  `codex-bridge.mjs`), and this ADR does not change that.

## Validation

### Tests — 2026-12-06

`PrototypeTests::subagentStartPlaysTheSpawnOverTheWork` (no art plays nothing and the beat is not replayed; with a
rule the Surprise plays once, a second start shares it, the pet returns to thinking, `SubagentStop` shows nothing, an
error preempts it) and the vocabulary checks in `pets_tests.cpp` and `plugin_tests.cpp`.
