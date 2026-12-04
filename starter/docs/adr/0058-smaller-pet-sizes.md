# 0058. Smaller pet sizes

- Status: Accepted
- Date: 2026-11-18

## Context

The pet's side was limited to 160–320 px: the window clamp, the Settings spin box, the preferences validator and
the player's render clamp each carried their own copy of those numbers. Users who want the pet as a small
companion on a crowded or high-density screen could not go below 160 px. The attention and snooze badges also had
fixed minimum diameters (26 and 22 px) that would cover a third of a smaller pet.

## Decision

- `Preferences::minSize` (80) and `Preferences::maxSize` (320) are the one source for the range. `PetWindow::setPetSize`,
  the Settings spin box and the `preferences.json` validator use them; the default stays 160 and the step 20.
- `Player::setRenderSize` accepts down to 64 px so the pixmap cache is not rendered larger than the window.
- The badge minimums drop to 16 and 14 px; larger sizes still use `width() / 8` and `width() / 10`.
- Touch hit boxes, walking and bubble placement already scale from the window size, so they are unchanged. A
  saved size between 80 and 159 was previously rejected as a damaged file; it is now valid, and older versions
  that read such a file treat it as damaged, which is acceptable because only this version writes it.

## Consequences

- A downgrade after choosing a size under 160 makes the older build ignore the file (it keeps the damaged file
  and starts with defaults).
- Touch regions are small at 80 px (head about 30 px wide); the margins reserved for opening sessions remain
  proportional.

## Validation

- 2026-11-18: `prototype-tests` and the events, alerts and behavior suites pass. `touchRegionsAndHolds` now also
  runs at 80 px and `restored.setPetSize(1)` checks the new minimum.
- 2026-11-18: the pet run at 80 px on KDE (xcb) draws crisply with the "Needs approval" bubble and the attention
  badge placed correctly.
