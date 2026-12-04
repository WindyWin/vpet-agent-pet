# 0059. Daily clock-in reminder at desktop sign-in

- Status: Accepted
- Date: 2026-12-01

## Context

The pet can run when the user signs in to the desktop. A clock-in reminder
should work before any agent session and should remember the answer across
restarts on the same day.

## Decision

Put an opt-in checkbox next to the existing start-at-login setting. When enabled,
the monitor offers the reminder once the pet is visible and the desktop is
unlocked. It uses the existing reminder policy and answer buttons. It can appear
without recent pointer activity so it can be read immediately after sign-in.

Save the local date in preferences once the user chooses Done or Skip today, or
once the usual limit on unanswered prompts is reached. Later uses the existing
10-minute delay for the current run.

## Consequences

A pet left running can remind again when it sees activity on the next local
date. The reminder runs every day, including weekends, and follows the pet's
mute and snooze settings.

## Validation

### Linux tests — 2026-12-01

`dailyClockInReminder` passed with Qt 6.12 offscreen. It exercises the settings
checkbox, lock and mute, the three answer actions, reopening on the same day,
and day rollover. The startup suite verified registration through a temporary
Linux autostart entry.
