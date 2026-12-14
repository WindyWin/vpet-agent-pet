#include "input_method.h"
#include <QList>
namespace pet::platform {
static bool known(const QByteArray &name) { return name == "fcitx" || name == "fcitx5" || name == "ibus"; }
std::optional<InputMethod> x11InputMethod(const QByteArray &module, const QByteArray &modules,
                                          const QByteArray &xmodifiers, bool fcitxPlugin, bool ibusDaemon) {
    auto name = module.trimmed().toLower();
    if (name.isEmpty()) {
        // A KDE Wayland session often lists several ("wayland;fcitx;ibus"), or names one only for X11 clients.
        for (const auto &entry : modules.toLower().split(';'))
            if (known(entry.trimmed())) { name = entry.trimmed(); break; }
    }
    if (name.isEmpty()) {
        if (xmodifiers.contains("@im=fcitx")) name = "fcitx";
        else if (xmodifiers.contains("@im=ibus")) name = "ibus";
    }
    if (!known(name)) return std::nullopt;
    if (name != "ibus" && fcitxPlugin) return InputMethod{"fcitx", false};
    // A release package cannot ship fcitx's plugin, but fcitx5 also answers as ibus, on the portal name. Qt's ibus
    // plugin looks for that only in portal mode when no ibus-daemon is installed.
    return InputMethod{"ibus", name != "ibus" || !ibusDaemon};
}
}
