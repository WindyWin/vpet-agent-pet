# Architecture decision records

Each record states one design decision: the context that forced it, what was
decided, its consequences, and the dated evidence that validated it. Records are in
the order the decisions were made. For a map of the code, start with the
[architecture overview](../architecture.md).

| ADR | Decision | Date |
| --- | --- | --- |
| [0001](0001-desktop-stack.md) | Desktop stack: C++17, Qt 6 Widgets, CMake and Ninja | 2026-10-04 |
| [0002](0002-module-boundaries.md) | Module boundaries | 2026-10-04 |
| [0003](0003-catalog-driven-playback.md) | Catalog-driven animation playback | 2026-10-04 |
| [0004](0004-preferences-storage.md) | Atomic preferences storage | 2026-10-04 |
| [0005](0005-local-event-transport.md) | Local event transport and session engine | 2026-10-04 |
| [0006](0006-provider-adapters.md) | Provider adapters and integration management | 2026-10-04 |
| [0007](0007-alert-presentation.md) | Monitor and alert presentation | 2026-10-04 |
| [0008](0008-window-behavior.md) | Window behavior and recovery (with the manual acceptance checklist) | 2026-10-04 |
| [0009](0009-linux-packaging.md) | Relocatable Linux package and per-user install | 2026-10-04 |
| [0010](0010-application-updates.md) | Verified component updates | 2026-10-04 |
| [0011](0011-idle-animation.md) | Idle variants and ambient fidgets | 2026-10-04 |
| [0012](0012-mood.md) | Mood and celebrations | 2026-10-05 |
| [0013](0013-touch-reactions.md) | Touch reactions | 2026-10-05 |
| [0014](0014-artwork-resource-file.md) | Artwork in a separate resource file | 2026-10-05 |
| [0015](0015-easter-eggs.md) | Easter eggs | 2026-10-05 |
| [0016](0016-walking.md) | Walking, crawling and climbing | 2026-10-05 |
| [0017](0017-session-focus.md) | Session focus: host registry, focus service and desktop backends | 2026-10-05 |
| [0018](0018-daily-recap.md) | Daily recap | 2026-10-06 |
| [0019](0019-wellness-reminders.md) | Wellness reminders | 2026-10-06 |
| [0020](0020-macos-port.md) | macOS port | 2026-10-06 |
| [0021](0021-active-animation.md) | Active animation styles | 2026-10-06 |
| [0022](0022-localization.md) | Localization: English and Vietnamese, switched live | 2026-10-06 |
| [0023](0023-arch-aur-package.md) | Arch Linux package for the AUR, built from a starter-only source tarball | 2026-10-07 |
| [0024](0024-windows-port.md) | Windows port and setup program | 2026-10-07 |
| [0025](0025-out-of-quota.md) | Out-of-quota animation from Claude StopFailure | 2026-10-07 |
| [0026](0026-background-waiting.md) | Background-job waiting from Claude Stop | 2026-10-07 |
| [0027](0027-update-overall-progress.md) | One overall progress bar for updates | 2026-10-07 |
| [0028](0028-pet-packs.md) | Pet packs: selectable pet characters | 2026-10-07 |
| [0029](0029-cues.md) | Cues: events decoupled from how a pet shows them | 2026-10-08 |
| [0030](0030-on-demand-pets.md) | On-demand pets: verified downloads of pets that are not bundled | 2026-10-08 |
| [0031](0031-behavior-runtime.md) | Behavior runtime: one arbiter for the pet's competing behaviors | 2026-10-08 |
| [0032](0032-windows-automatic-updates.md) | Windows automatic updates through verified Setup upgrades | 2026-10-08 |
| [0033](0033-plugin-packs.md) | Plugin packs: catalog fragments merged into a pet | 2026-10-08 |
| [0034](0034-custom-events.md) | Custom events and plugin event rules | 2026-10-08 |
| [0035](0035-built-in-triggers-as-rules.md) | The pet's own triggers as rules | 2026-10-09 |
| [0036](0036-fat-cat-pet.md) | Fat Cat, the first on-demand pet | 2026-10-09 |
| [0037](0037-drawn-pets.md) | Kuro and Yun, pets drawn from code | 2026-10-09 |
| [0038](0038-reminder-confirm-and-snooze.md) | Confirmable reminders, re-remind and Snooze | 2026-10-09 |
| [0039](0039-whale-girl-pet.md) | Whale Girl, a pet from a PNG animation pack | 2026-10-10 |
| [0040](0040-break-buddy-and-meal-reminders.md) | Break Buddy and animated meal reminders | 2026-10-13 |
| [0041](0041-additional-agent-providers.md) | Provider registry, OpenCode and Antigravity | 2026-10-14 |
| [0041 — packs](0041-packs.md) | Pack archive format, storage, trust and compatibility (#92) | 2026-10-16 |
| [0042](0042-xwayland-scale-follow.md) | Keep the pet's size when XWayland's scale changes | 2026-10-16 |
| [0043](0043-native-wayland-layer-shell.md) | Native Wayland through layer-shell | 2026-10-16 |
| [0044](0044-qt-release-licensing.md) | Qt notices and corresponding source in releases | 2026-10-16 |
| [0045](0045-herdr-plugin.md) | Herdr plugin startup, installation and Open navigation limits | 2026-10-19 |
| [0046](0046-quota-panel.md) | Plan limits footer in the session popup | 2026-10-19 |
| [0047](0047-direct-agent-interactions.md) | Direct agent interactions | 2026-10-19 |
| [0048](0048-codex-interaction-bridge.md) | Codex interaction bridge over the app-server daemon | 2026-10-19 |
| [0049](0049-claude-interaction-hooks.md) | Claude Code interaction hooks | 2026-10-19 |
| [0051](0051-interactions-in-install-packs.md) | Agent conversations in the install packs | 2026-10-19 |
| [0052](0052-tool-aware-animations.md) | Tool-aware activity animations | 2026-10-17 |
| [0053](0053-turn-choreography.md) | Turn choreography: a getting-ready beat | 2026-10-17 |
| [0054](0054-command-aware-activity.md) | Command-aware activity for shell tools | 2026-10-20 |
| [0055](0055-bedtime-animations.md) | Tired working, sleepy completion and overnight rest | 2026-10-25 |
| [0056](0056-installation-repair.md) | Repair an installed version with a fresh verified package | 2026-10-27 |
| [0057](0057-automatic-restart-and-preference-saves.md) | Restart automatically for startup-only changes; reliable preference saves | 2026-11-04 |
| [0058](0058-smaller-pet-sizes.md) | Allow the pet to be as small as 80 px | 2026-11-18 |
| [0059](0059-daily-clock-in-reminder.md) | Daily clock-in reminder at desktop sign-in | 2026-12-01 |
| [0060](0060-restart-on-request-and-use-imported-packs.md) | Restart on request; offer to use an imported pet or plugin | 2026-12-04 |
| [0061](0061-settings-pages.md) | Settings as sidebar pages | 2026-12-04 |
| [0062](0062-publish-the-packages-main-built.md) | Publish the packages main built | 2026-12-04 |
| [0063](0063-seen-requests.md) | Seen requests calm the pet down | 2026-12-06 |
| [0064](0064-subagent-spawn.md) | Subagent spawn moment | 2026-12-06 |
| [0065](0065-clock-in-days-and-page.md) | Clock-in days and page | 2026-12-07 |
| [0066](0066-todo-lists.md) | Todo lists in Markdown, one per project (built) | 2026-12-13 |
| [0067](0067-input-methods-on-x11.md) | Input methods for X11 windows | 2026-12-14 |
| [0068](0068-todo-overview.md) | Todo overview page and list switcher (proposed) | 2026-12-14 |
| [0069](0069-subtasks-and-the-recap-of-finished-tasks.md) | Subtasks, finished tasks in the daily recap, bubbles that lay out their message | 2026-12-15 |
| [0070](0070-session-process-watch.md) | End sessions whose agent process exited; Settings shows when each agent was last heard | 2026-12-22 |
| [0071](0071-opencode-quota-stops.md) | OpenCode rate limits and exhausted credits show as out of quota | 2026-12-23 |
| [0072](0072-weekly-and-monthly-recaps.md) | Recaps of the last 7 days and of the month, with month totals kept for 13 months | 2026-12-25 |
| [0073](0073-opencode-shell-commands.md) | OpenCode shell commands are classed and checked for danger in the hook | 2026-12-27 |

## Writing a record

Add the next number as `NNNN-short-slug.md` with this shape, and a row above:

```markdown
# NNNN. Title

- Status: Accepted
- Date: YYYY-MM-DD

## Context
## Decision
## Consequences
## Validation
```

Validation holds dated evidence (`### <what> evidence — YYYY-MM-DD`): what was
run, on which host and Qt version, what passed, and what remains open. Later
evidence for the same decision is appended there. A decision that replaces an
earlier one sets the old record's status to `Superseded by NNNN` instead of
rewriting it.
