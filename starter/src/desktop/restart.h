#pragma once
#include <QObject>
#include <functional>

namespace pet::restart {
// Some changes (the chosen pet, plugin choices, installed, updated or removed packs) are read only at startup. Each
// records why a restart is waiting; Settings shows them with a Restart now button and asks once more when it closes, and
// an import offers to use the new pack at once. Nothing restarts without the user asking for it.
enum Reason { Pet = 1, Plugins = 2, Packs = 4 };
// Announces every change to what is waiting.
class Tracker : public QObject {
    Q_OBJECT
signals:
    void changed();
};
Tracker &tracker();
// Records (or, for Pet and Plugins, withdraws) a reason. A pack change cannot be withdrawn: it is already staged.
void need(Reason reason, bool needed = true);
int pending(); // The Reason bits waiting for a restart; 0 for none.
void clear();  // Forgets every reason, as tests start over.
// The running pet installs a handler that relaunches it. Without one (tests, --no-persist, --smoke-test) `available`
// is false, and the user is told to restart by hand.
void setHandler(std::function<void()> handler);
bool available();
void now(); // Relaunches at once; does nothing without a handler.
}
