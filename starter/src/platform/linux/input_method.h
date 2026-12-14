#pragma once
#include <QByteArray>
#include <optional>
namespace pet::platform {
struct InputMethod {
    QByteArray module;   // QT_IM_MODULE
    bool portal = false; // IBUS_USE_PORTAL
};
// The input context an X11 window needs to reach fcitx5 or ibus, from QT_IM_MODULE, QT_IM_MODULES and XMODIFIERS
// (docs/adr/0067-input-methods-on-x11.md). Nothing when the session names neither, or names something else.
std::optional<InputMethod> x11InputMethod(const QByteArray &module, const QByteArray &modules,
                                          const QByteArray &xmodifiers, bool fcitxPlugin, bool ibusDaemon);
}
