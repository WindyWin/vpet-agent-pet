# 0061. Settings as sidebar pages

- Status: Accepted
- Date: 2026-12-04

## Context

Settings had grown to three long tabs (General, Pet, Startup and agents) plus Plugins. Alerts sat beside the
language and size, reminders were split between General and Pet, the clock-in reminder and the restart bar
(ADR 0060) had no natural home, and long combo-box labels carried their own explanations. Failures such as
"cannot change start at login" opened a separate message box.

## Decision

- `desktop/settings_layout.h` provides `SettingsDialog` (themed for light and dark palettes, with the app icon)
  and `SettingsPages`: a sidebar list of pages, each a scrollable form of titled cards (`settingsSection`). Below
  a minimum width the sidebar collapses into a page selector.
- Pages: **Pet** (appearance, behavior, pet packs), **Alerts and reminders** (alerts, reminders, daily schedule,
  clock-in), **Agents** (integrations, conversations), **Plugins**, **General** (language, startup, updates).
- Choices keep short labels; `addSettingsChoice` shows the selected option's explanation beneath it. Integration
  paths and setup notes move into a Details disclosure. Errors such as a failed login-start change show inline.
- The restart bar and the save status sit in a footer with Close. Quit stays in the pet and tray menus.
- A language change rebuilds Settings on the same page, size, focus and scroll position; a restart reopens it on
  the page it showed (`--settings-tab`, ADR 0060).

## Consequences

Docs name pages instead of tabs (for example **Settings → General → Startup**). Tests find pages through the
`settingsNavigation` list. The app icon is now also a Qt resource for the dialog's window icon.

## Validation

### Unit tests — 2026-12-04

`ctest --test-dir build -j 8` on Linux (Qt 6.12, offscreen): 35/35 passed, including the language rebuild and
plugin-page tests updated for pages. The layout has not yet been checked by eye on Windows or macOS, or with
the compact selector at narrow widths.
