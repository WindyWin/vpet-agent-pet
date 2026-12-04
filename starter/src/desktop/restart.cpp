#include "restart.h"

namespace pet::restart {
static std::function<void()> &handler() {
    static std::function<void()> value;
    return value;
}
static int &reasons() {
    static int value = 0;
    return value;
}
Tracker &tracker() {
    static Tracker value;
    return value;
}
void need(Reason reason, bool needed) {
    if (reason == Packs) needed = true;
    const int next = needed ? reasons() | reason : reasons() & ~reason;
    if (next == reasons()) return;
    reasons() = next;
    emit tracker().changed();
}
int pending() { return reasons(); }
void clear() {
    if (!reasons()) return;
    reasons() = 0;
    emit tracker().changed();
}
void setHandler(std::function<void()> value) { handler() = std::move(value); }
bool available() { return static_cast<bool>(handler()); }
void now() {
    if (handler()) handler()();
}
}
