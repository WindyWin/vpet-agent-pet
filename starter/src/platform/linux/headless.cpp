#include "platform/headless.h"
#include "input_method.h"
#include "process.h"
#ifdef AGENT_PET_HAVE_WAYLAND
#include "layer_shell_probe.h"
#endif
#include <QDir>
#include <QFileInfo>
#include <QLibraryInfo>
#include <QStandardPaths>
namespace pet::platform {
std::unique_ptr<ProcessServices> createProcessServices() { return std::make_unique<LinuxProcesses>(); }
bool desktopSessionAvailable(const QProcessEnvironment &environment) {
    return !environment.value("DISPLAY").isEmpty() || !environment.value("WAYLAND_DISPLAY").isEmpty();
}
// A packaged build (bin/qt.conf points at ../plugins) must find the plugins it ships, not the system's.
static QDir pluginFolder() {
    const QDir bin = QFileInfo(QFileInfo("/proc/self/exe").symLinkTarget()).dir();
    return QDir(bin.exists("qt.conf") ? bin.filePath("../plugins") : QLibraryInfo::path(QLibraryInfo::PluginsPath));
}
#ifdef AGENT_PET_HAVE_WAYLAND
// Native Wayland leaves window placement to the compositor, so the pet places itself on a layer-shell
// surface (docs/adr/0043-native-wayland-layer-shell.md). That needs the compositor's support and Qt's Wayland plugin.
static bool nativeWaylandUsable() {
    if (qEnvironmentVariable("AGENT_PET_PLATFORM").toLower() == "xcb") return false;
    if (qEnvironmentVariableIsEmpty("WAYLAND_DISPLAY")) return false;
    const QDir plugins = pluginFolder();
    // Qt 6.10 ships one plugin; earlier 6.x ship the generic and EGL ones. Each answers to QT_QPA_PLATFORM=wayland.
    const bool plugin = plugins.exists("platforms/libqwayland.so") || plugins.exists("platforms/libqwayland-generic.so")
                        || plugins.exists("platforms/libqwayland-egl.so");
    if (!plugin) return false;
    return compositorHasLayerShell();
}
#endif
static void choosePlatform() {
    // An explicit Qt platform wins.
    if (!qEnvironmentVariableIsEmpty("QT_QPA_PLATFORM")) return;
#ifdef AGENT_PET_HAVE_WAYLAND
    if (nativeWaylandUsable()) {
        qputenv("QT_QPA_PLATFORM", "wayland");
        // Only the pet's own windows become layer surfaces; menus and dialogs stay ordinary xdg windows.
        qputenv("AGENT_PET_LAYER_SHELL", "1");
        return;
    }
#endif
    // Otherwise keep the XWayland default.
    if (!qEnvironmentVariableIsEmpty("DISPLAY")) qputenv("QT_QPA_PLATFORM", "xcb");
}
// What choosing the input context changed, to be put back once Qt has read it: programs the pet starts must not
// inherit it.
static QList<std::pair<QByteArray, std::optional<QByteArray>>> changed;
static void change(const char *name, const std::optional<QByteArray> &value) {
    changed.append({name, qEnvironmentVariableIsSet(name) ? std::optional(qgetenv(name)) : std::nullopt});
    if (value) qputenv(name, *value);
    else qunsetenv(name);
}
// An X11 window reaches an input method only through a Qt plugin named in the environment; Wayland's own text
// input needs none. The platform may be inherited (an update restarts the pet), so this looks at it, not at who set it.
static void chooseInputMethod() {
    if (!qgetenv("QT_QPA_PLATFORM").startsWith("xcb")) return;
    const bool fcitxPlugin = pluginFolder().exists("platforminputcontexts/libfcitx5platforminputcontextplugin.so");
    const auto method = x11InputMethod(qgetenv("QT_IM_MODULE"), qgetenv("QT_IM_MODULES"), qgetenv("XMODIFIERS"),
                                       fcitxPlugin, !QStandardPaths::findExecutable("ibus-daemon").isEmpty());
    if (!method) return;
    change("QT_IM_MODULES", std::nullopt); // Qt 6.7+ prefers this list to QT_IM_MODULE.
    change("QT_IM_MODULE", method->module);
    if (method->portal) change("IBUS_USE_PORTAL", QByteArray("1"));
}
void bootstrapGui() {
    choosePlatform();
    chooseInputMethod();
}
void restoreGuiEnvironment() {
    for (const auto &[name, value] : std::as_const(changed)) {
        if (value) qputenv(name.constData(), *value);
        else qunsetenv(name.constData());
    }
    changed.clear();
}
}
