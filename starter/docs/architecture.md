# Architecture

Agent Pet is one C++17 / Qt 6 Widgets binary, built with CMake and Ninja
([0001](adr/0001-desktop-stack.md)). Headless subcommands (`hook`, `emit`,
`integration`, `autostart`) run with Qt Core only; the GUI pet owns the event
socket, the window and the update controller. Design decisions, with the evidence
that validated each one, are recorded as [architecture decision records](adr/README.md).

The root README has the [end-to-end architecture chart](../../README.md#architecture-at-a-glance).

The `.agentpet` format, per-user storage, trust levels and compatibility contract are
defined in [ADR 0041 — Packs](adr/0041-packs.md). The code map below describes the
implementation.

## Code map

| Area | Code | Decision |
| --- | --- | --- |
| Module and library split | `src/*`, `CMakeLists.txt` | [0002](adr/0002-module-boundaries.md) |
| Event transport, sessions | `src/ipc`, `src/sessions`, [events](events.md) | [0005](adr/0005-local-event-transport.md) |
| Provider hooks, integration setup | `src/providers`, [integrations](integrations.md) | [0006](adr/0006-provider-adapters.md), [0041](adr/0041-additional-agent-providers.md) |
| Plan limits | `src/quota/service.*`, `src/desktop/quota_panel.*` | [0046](adr/0046-quota-panel.md) |
| Alerts, bubble, badge | `src/desktop/monitor.*`, `src/sessions` | [0007](adr/0007-alert-presentation.md), [0063](adr/0063-seen-requests.md) |
| Direct agent interactions (core, stream, desktop preview and panel; opt-in) | `src/interactions`, `src/platform/local_stream`, `src/desktop/conversation*`, [interactions](interactions.md), [specification](../../docs/design/agent-interactions-spec.md) | [0047](adr/0047-direct-agent-interactions.md) |
| Open a session's host | `src/hosts`, `src/platform` | [0017](adr/0017-session-focus.md) |
| Preferences | `src/settings` | [0004](adr/0004-preferences-storage.md) |
| Window, menus, recovery | `src/desktop` | [0008](adr/0008-window-behavior.md) |
| Pets, playback and catalog | `src/animation` (`Catalog`, `PetLibrary`, `Player`), `assets/<id>/`, `cmake/pets.cmake`, [pets](pets.md) | [0003](adr/0003-catalog-driven-playback.md), [0014](adr/0014-artwork-resource-file.md), [0028](adr/0028-pet-packs.md) |
| Local pet folders | `src/animation/local_pet.*`, `PetLibrary`, `Catalog::read`, Settings Character picker and About | [0041 — packs](adr/0041-packs.md), [manual installation](pets.md#installing-a-local-pet) |
| Cues (event → animation mapping) | `src/animation/cues.json`, `Catalog::stateFor`, `Player::play`/`pool` | [0029](adr/0029-cues.md) |
| Behavior runtime (which behavior may show) | `src/behavior/runtime.*`, `src/animation/stage.*`, producers in `Monitor`, `PetWindow`, `Ambient`, `EasterEggs` | [0031](adr/0031-behavior-runtime.md) |
| Plugin packs (catalog fragments, Settings → Plugins) | `src/animation/plugins.*`, `PetLibrary::setPlugins`, `src/desktop/plugin_list.*`, [plugins](plugins.md) | [0033](adr/0033-plugin-packs.md) |
| Custom events and plugin rules (`events.json`) | `Event` (`kind: custom`), `src/animation/event_rules.*`, `Monitor::react`, `agent-pet emit --custom`, [events](events.md#custom-events) | [0034](adr/0034-custom-events.md) |
| The pet's own triggers as rules | `src/animation/triggers.json`, `EventRules` on `Player::rules()`, `EasterEggs`, `Mood::celebrate`, `Stage`, [plugins](plugins.md#the-pets-own-triggers) | [0035](adr/0035-built-in-triggers-as-rules.md) |
| Local pet packs and gallery migration | `PetLibrary`, `src/animation/local_pet.*`, `src/packs/`, `PetWindow::migrateLegacyPet` | [0041](adr/0041-packs.md) |
| VPet mod import and Steam workshop discovery | `src/packs/vpet_mod.*` (LPS/PNG conversion and report), `src/packs/steam_workshop.*` (local library discovery), `src/desktop/vpet_import.*` (background conversion and consent) | [0041](adr/0041-packs.md), [import guide](pets.md#convert-a-vpet-workshop-mod) |
| Idle, active, mood, touch, eggs, walking | `src/animation`, `src/desktop` | [0011](adr/0011-idle-animation.md), [0021](adr/0021-active-animation.md), [0012](adr/0012-mood.md), [0013](adr/0013-touch-reactions.md), [0015](adr/0015-easter-eggs.md), [0016](adr/0016-walking.md) |
| Todo lists (Markdown files, project matching, due dates and reminders, notes and pictures, panel, chip, `agent-pet todo`) | `src/todo`, `src/ipc/todo_command.cpp`, `src/desktop/todo_panel.*`, `src/desktop/todo_overview.cpp`, `src/desktop/todo_menu.cpp`, `src/desktop/todo_switcher.*`, `src/desktop/todos.*`, `PetWindow::todoChip` | [0066](adr/0066-todo-lists.md), [0068](adr/0068-todo-overview.md), [0069](adr/0069-subtasks-and-the-recap-of-finished-tasks.md), [specification](../../docs/design/todo-spec.md) |
| Ending sessions whose agent exited; last event per provider | `src/sessions/process_watch.*`, `Sessions::end`/`lastHeard`, `platform::sessionProcessIdentity`, `PetWindow::heardNote` | [0070](adr/0070-session-process-watch.md) |
| Recap, wellness | `src/sessions/recap.*`, `src/desktop/wellness.*` | [0018](adr/0018-daily-recap.md), [0072](adr/0072-weekly-and-monthly-recaps.md), [0019](adr/0019-wellness-reminders.md) |
| Snooze, re-remind | `src/desktop/snooze.*` | [0038](adr/0038-reminder-confirm-and-snooze.md) |
| Packaging, updates | `scripts/package*.py`, `src/updates`, [install](install.md) | [0009](adr/0009-linux-packaging.md), [0010](adr/0010-application-updates.md) |
| macOS | `src/platform/macos`, `src/platform/posix` | [0020](adr/0020-macos-port.md) |
| Windows | `src/platform/windows`, `packaging/windows` | [0024](adr/0024-windows-port.md) |
| Translations, language choice | `src/i18n`, `translations/`, [translations](i18n.md) | [0022](adr/0022-localization.md) |

The [platform refactor plan](platform-refactor-plan.md) describes the platform
seams; [platform services](../src/platform/README.md) lists their build
registration. Desktop behavior is accepted by hand with the
[manual acceptance checklist](adr/0008-window-behavior.md#manual-acceptance-checklist).

### Shared release components

`package.py` emits format 3 manifests. `updates/release.cpp` validates their exact
version-local or content-addressed URLs before the controller fetches changed
components. `release_blobs.py` publishes immutable runtime/artwork archives to
the non-latest `release-blobs` prerelease and plans retention with a dry-run default.
Full Linux packages remain the fallback for older readers. See ADR 0010 and 0014
for the compatibility and retention policy.

Pack discovery uses `packs/sources` (`pet_sources`, Qt Network): strict versioned
HTTPS catalogs, per-user source configuration and last-good caches, and bounded
size/digest-verified temporary downloads. `desktop/source_browser` provides manual
browse/refresh/install/update/remove and terms consent, then calls the existing
`packs/installer` transaction pipeline. Preview decoding is bounded; catalog text
is inert. Neither catalog refresh nor installation enables a plugin or integration.
`packs/updater` schedules daily checks under the app updater's automatic-check
policy. Separate per-source opt-ins allow verified updates with unchanged terms
to enter the same restart transaction. App-owned origin records commit with each
payload; source revocation revisions prevent re-added URLs from restoring old
consent. Local and direct-URL imports remain without an update source.
See [source publishing and usage](pack-sources.md).

## VPet arrival and exit variants — 2026-10-21

VPet's `starting` state now has three weighted choices (2/1/1), and `closing`
has four (2/2/1/1), configured through the existing catalog `variants` and
playback weights. `Player::choose()` draws once on entry; the lifecycle states
retain `once` → `idle` and `once` → `stop`. No runtime, cue vocabulary,
preference, or schema changes are needed. `closing_angry` remains separate,
and `turn-start` retains `Switch/Up/Nomal`. Other pets' catalogs are unchanged.

Five original sequences were imported through `scripts/add_sequences.py`, adding
85 PNGs and 10,556,682 bytes (10.07 MiB). The manifest and remaining-animation
inventory were regenerated. Sampled original frames were inspected for arrival
and departure continuity, transparency, and distinct gestures; the longer portal
exit lasts 4,125 ms, within the runtime's existing 10-second shutdown bound.
A live desktop pacing walkthrough remains manual acceptance.

Validation is recorded in the [implementation plan](superpowers/plans/2026-10-21-vpet-arrival-exit-variants.md).
