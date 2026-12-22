#include "process_watch.h"
#include <iterator>

namespace pet {
bool ProcessWatch::watches(const QString &provider) { return provider != "opencode"; }
QStringList ProcessWatch::sweep(const Sessions &sessions, qint64 now, const Identity &identity) {
    if (!identity || (last_ && now >= last_ && now - last_ < intervalMs)) return {};
    last_ = now;
    QStringList gone;
    const auto &records = sessions.records();
    for (auto it = seen_.begin(); it != seen_.end();) it = records.contains(it.key()) ? std::next(it) : seen_.erase(it);
    for (auto it = records.begin(); it != records.end(); ++it) {
        const auto &session = it.value();
        if (!watches(session.provider) || session.host.pids.isEmpty()) { seen_.remove(it.key()); continue; }
        const auto current = identity(session);
        auto seen = seen_.find(it.key());
        // New pids mean a new hook ancestry, such as the client started again on the same session: look afresh.
        if (seen != seen_.end() && seen->pids != session.host.pids) { seen_.erase(seen); seen = seen_.end(); }
        if (seen == seen_.end()) {
            if (!current.isEmpty()) seen_.insert(it.key(), {session.host.pids, current, 0});
            continue;
        }
        if (current == seen->identity) { seen->misses = 0; continue; }
        // Missing, or a reused pid now running another process under the agent's name.
        if (++seen->misses >= missesToEnd) { gone << it.key(); seen_.erase(seen); }
    }
    return gone;
}
}
