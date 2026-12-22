#pragma once
#include "state.h"
#include <QHash>
#include <QStringList>
#include <functional>

namespace pet {
// Ends sessions whose agent process has exited (docs/adr/0070-session-process-watch.md). Antigravity sends no
// session end, and a killed or crashed client of any provider sends none either, so such a session stayed listed,
// and could keep the pet busy, until it expired after Sessions::expiryMs. About once a minute this checks the agent
// process the hook found among its ancestors (the session's host pids) with the same identity a restart checks.
// Only a session whose process was verified alive, and is then missing on two checks in a row with the same pids,
// counts as gone: an agent the platform cannot verify, or one read wrongly once, keeps expiring as before.
class ProcessWatch {
public:
    static constexpr qint64 intervalMs = 60 * 1000;
    static constexpr int missesToEnd = 2;
    // The live identity of the session's agent process, or empty (platform::sessionProcessIdentity in the app).
    using Identity = std::function<QString(const Session &)>;
    // The keys of sessions whose agent process is gone; empty until the next interval has passed since the last look.
    QStringList sweep(const Sessions &sessions, qint64 now, const Identity &identity);
    // Whether a provider's session is ever ended this way. OpenCode 2 reports its own sessions closing (presence),
    // and one OpenCode server process can outlive many sessions, so OpenCode keeps its own signals.
    static bool watches(const QString &provider);
private:
    struct Seen { QVector<qint64> pids; QString identity; int misses = 0; };
    QHash<QString, Seen> seen_;
    qint64 last_ = 0;
};
}
