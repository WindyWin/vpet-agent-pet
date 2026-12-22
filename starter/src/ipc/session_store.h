#pragma once
#include "sessions/state.h"
namespace pet {
// Updater checkpoints for platforms with verifiable process identities. Unknown or exited agent processes are never restored.
bool saveSessions(const QString &path, const Sessions &sessions);
bool loadSessions(const QString &path, Sessions &sessions, qint64 now);
// The live identity of the session's agent process, as the checkpoint records it; empty when it cannot be verified.
QString sessionIdentity(const Session &session);
}
