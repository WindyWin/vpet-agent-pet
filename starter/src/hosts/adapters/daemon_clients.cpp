#include "daemon_clients.h"
#include "herdr.h"
#include <QDir>
#include <QFileInfo>

namespace pet::hosts::daemon_clients {
namespace {
// The same directory, spelled as given or through its symbolic links.
bool sameDirectory(const QString &a, const QString &b) {
    if (a.isEmpty() || b.isEmpty()) return false;
    if (QDir::cleanPath(a) == QDir::cleanPath(b)) return true;
    const auto canonical = QFileInfo(a).canonicalFilePath();
    return !canonical.isEmpty() && canonical == QFileInfo(b).canonicalFilePath();
}
class DaemonClientLocator : public Locator {
public:
    DaemonClientLocator(std::shared_ptr<const platform::ProcessServices> processes, QMap<QString, QString> executables,
                        const Registry &registry)
        : processes_(std::move(processes)), executables_(std::move(executables)), registry_(registry) {}
    Located locate(const HostContext &, const FocusSubject &subject) override {
        const auto executable = executables_.value(subject.provider);
        if (executable.isEmpty() || subject.project.isEmpty()) return {};
        QVector<HostContext> hosts;
        for (const auto &client : processes_->terminalClients(executable)) {
            if (!sameDirectory(client.workingDirectory, subject.project)) continue;
            const auto ancestors = processes_->ancestors(client.pid);
            const auto host = registry_.capture(client.environment, ancestors, processes_->names(ancestors));
            if (host.isNull()) continue;
            if (host.adapter == herdr::id) return {}; // herdr knows its panes' sessions; this does not.
            hosts.append(host);
        }
        if (hosts.size() > 1) return {Resolution::Ambiguous, {}};
        if (hosts.size() == 1) return {Resolution::Resolved, hosts.first()};
        return {};
    }
private:
    std::shared_ptr<const platform::ProcessServices> processes_;
    QMap<QString, QString> executables_;
    const Registry &registry_;
};
}
std::unique_ptr<Locator> locator(std::shared_ptr<const platform::ProcessServices> processes, QMap<QString, QString> executables,
                                 const Registry &registry) {
    return std::make_unique<DaemonClientLocator>(std::move(processes), std::move(executables), registry);
}
}
