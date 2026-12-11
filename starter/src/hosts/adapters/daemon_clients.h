#pragma once
#include "hosts/focus_service.h"
#include "platform/contracts/process.h"
#include <QMap>

namespace pet::hosts::daemon_clients {
// Finds the terminal of a session whose hooks run in a shared daemon. Codex runs hooks
// from one app-server daemon for all of its terminal clients, so the hook's environment
// and ancestry name whichever terminal started the daemon, not the session's own.
//
// At Open time it looks for the provider's interactive clients (`executable`, attached
// to a terminal) whose working directory is the session's project, and captures each
// one's host from its own environment and ancestry:
//   - a client inside herdr leaves the decision to the herdr locator, which knows the
//     sessions of its panes, so nothing is resolved here;
//   - otherwise one client is the session's host, and several are Ambiguous: focus
//     never breaks a tie;
//   - no client keeps the captured host for the next locator.
// Register it before the herdr locator.
std::unique_ptr<Locator> locator(std::shared_ptr<const platform::ProcessServices> processes,
                                 QMap<QString, QString> executables = {{"codex", "codex"}},
                                 const Registry &registry = Registry::builtin());
}
