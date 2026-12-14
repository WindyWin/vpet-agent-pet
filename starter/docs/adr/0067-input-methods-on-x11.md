# 0067 - Input methods for X11 windows

Status: Accepted

## Context

The Linux release packages run through X11 (XWayland on Wayland). Qt 6 has no XIM support: an X11 window reaches an
input method only through a Qt input context plugin named in `QT_IM_MODULE`. The packages shipped none, so
Vietnamese (and any other input method, and dead keys) could not be typed in the pet's text boxes. KDE's Wayland
setup also leaves `QT_IM_MODULE` unset on purpose, so only `XMODIFIERS` names fcitx.

fcitx5's own Qt plugin uses Qt's private interfaces, so the system's copy cannot load into the bundled Qt.

## Decision

- The packages ship Qt's `ibus` and `compose` input context plugins.
- When the platform is `xcb`, the pet chooses the module from `QT_IM_MODULE`, then `QT_IM_MODULES`, then
  `XMODIFIERS`: fcitx's plugin where it can be loaded, otherwise `ibus`, which fcitx5 also answers to.
- Without `ibus-daemon`, Qt's ibus plugin quietly falls back to compose, so for fcitx the pet also sets
  `IBUS_USE_PORTAL=1`, which fcitx5 serves.
- Both variables are put back once `QApplication` exists: programs the pet starts do not inherit them.
- Native Wayland (layer-shell) is left alone: Qt uses the compositor's text input there.

Not chosen: building fcitx5-qt against the bundled Qt. It is another dependency to build and keep in step, for a
protocol fcitx5 already offers through ibus.

## Consequences

Users of fcitx5 and ibus can type in the pet without setting anything. fcitx5 needs its IBus frontend, which is on
by default. An input method that only fcitx's plugin serves well would still need that plugin.

## Validation

### Input context evidence — 2026-12-14

KDE Plasma (Wayland) with fcitx5 5.1.25 and Ngó Sen 1.16.0, `XMODIFIERS=@im=fcitx`, `QT_IM_MODULE` unset. fcitx5
listed no input context for the installed 0.21.0 pet. A package built locally with system Qt 6.12.1 loaded its
bundled ibus plugin and was listed as `program:agent-pet frontend:ibus`, and Vietnamese typed correctly in it by
hand with Ngó Sen. Open: the same check with the release's Qt 6.5.3.
