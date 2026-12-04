# 0060. Restart on request, and offer to use an imported pack

- Status: Accepted
- Date: 2026-12-04
- Partly supersedes: [0057](0057-automatic-restart-and-preference-saves.md) (the debounced automatic restart)

## Context

ADR 0057 relaunched Agent Pet 1.5–2.5 s after any startup-only change. A UX review found three problems:

- Importing a pet or a plugin restarted the app but never selected the pet or turned the plugin on, so nothing
  changed on screen. The user then had to pick it in Settings and sit through a second restart.
- The restart closed Settings and any message box while the user was still reading or toggling several plugins,
  and the new run did not reopen Settings or say what changed.
- Wording disagreed with behavior ("Remove on the next start?" followed by an immediate restart; "Loads the next
  time Agent Pet starts" in the plugin list), and background pack updates still said to restart by hand.

## Decision

- `desktop/restart.h` records *why* a restart is waiting (`Pet`, `Plugins`, `Packs`) instead of running a timer.
  Choosing the running pet again, or restoring the plugin choice this run loaded, withdraws the reason; a staged
  pack change cannot be withdrawn. Background pack updates record `Packs` through `packs::Updater::staged`.
- Nothing restarts unasked. Settings shows a bar listing what waits with **Restart now**; closing Settings asks
  once (Restart now / Later) and does not ask again for reasons already put off.
- Every staged pack change goes through `packChanged` (`pack_controls.h`). The pet window answers it: a new pet
  asks **Use it now?** (saves the choice, restarts once), a new plugin asks to turn it on (restarts only when it is
  for the running pet), an update or removal of a pack in use offers a restart, anything else only says when it
  applies. Without a pet window (or a restart handler) the old "restart by hand" text remains.
- The relaunch carries `--settings-tab` when Settings was open, so it reopens where the user was, and
  `--restarted <reasons>` so the pet says what the restart applied ("Now showing Doro.").

## Consequences

A pet choice now costs one extra click (Restart now) but never closes Settings mid-edit. Import is one step
instead of three. `restart::request/cancel` are gone; callers use `need` and `now`.

## Validation

### Unit tests — 2026-12-04

`ctest --test-dir build -j 8` on Linux (Qt 6.12, offscreen): 35/35 passed, including the new
`choosingAPetWaitsForARestart`, `closingSettingsAsksOnceToRestart` and `importOffersToUseTheNewPet`. The relaunch
arguments and the after-restart remark have not yet been exercised on a real desktop or on Windows.
