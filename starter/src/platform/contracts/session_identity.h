#pragma once
#include <QString>
#include <QStringList>
#include <QVector>
namespace pet::platform {
// The program names an agent's own process runs under. A provider's id names it, except Antigravity: its CLI
// is `agy`, and "antigravity" is kept for the editor as before.
inline QStringList agentProcessNames(const QString &provider) {
    if (provider == "antigravity") return {"agy", "antigravity"};
    return {provider};
}
// Stable identity of a live agent process; empty if no candidate can be verified.
QString sessionProcessIdentity(const QString &provider, const QVector<qint64> &pids);
}
