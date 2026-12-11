#include "hosts/adapters/daemon_clients.h"
#include "hosts/adapters/generic.h"
#include "hosts/adapters/herdr.h"
#include "hosts/adapters/konsole.h"
#include "hosts/adapters/tmux.h"
#include "hosts/focus_service.h"
#ifdef PET_TEST_POSIX
#include "platform/posix/commands.h"
#endif
#include "platform/unsupported/unsupported.h"
#include "sessions/state.h"
#include <QJsonDocument>
#include <QElapsedTimer>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QTest>

// Session focus contracts with fake adapters, backends and services: no desktop,
// D-Bus session or installed terminal is needed.
using pet::hosts::FocusService;
using pet::hosts::HostContext;
using pet::platform::ActiveState;
using pet::platform::Outcome;
using pet::platform::WindowRequest;

namespace {
struct Backend : pet::platform::DesktopBackend {
    QString name, need;
    Outcome outcome = Outcome::TargetNotFound;
    ActiveState state = ActiveState::Unknown;
    QVector<WindowRequest> requests;
    QStringList *log = nullptr;
    Backend(QString name, Outcome outcome, QString need = {}) : name(std::move(name)), need(std::move(need)), outcome(outcome) {}
    QString id() const override { return name; }
    QString requirement() const override { return need; }
    Outcome activate(const WindowRequest &request) override {
        requests.append(request);
        if (log) *log << name + ":" + pet::hosts::joinPids(request.pids);
        return outcome;
    }
    ActiveState active(const WindowRequest &request) override { requests.append(request); return state; }
};
struct Selector : pet::hosts::Activation {
    QString name;
    Outcome outcome = Outcome::Confirmed;
    bool raiseAnyway = true;
    QStringList selected;
    QStringList *log = nullptr;
    explicit Selector(QString name) : name(std::move(name)) {}
    QString id() const override { return name; }
    Outcome select(const HostContext &host) override {
        selected << host.target;
        if (log) *log << name + " select " + host.target;
        return outcome;
    }
    bool raiseAfterFailedSelection() const override { return raiseAnyway; }
};
struct Runner : pet::platform::CommandRunner {
    QVector<pet::platform::Command> commands;
    QMap<QString, Outcome> outcomes; // By first non-socket argument.
    QByteArray clients;
    QStringList *log = nullptr;
    Outcome run(const pet::platform::Command &command, QByteArray *output) override {
        commands.append(command);
        const auto verb = command.arguments.value(command.arguments.indexOf("-S") == 0 ? 2 : 0);
        if (log) *log << command.program + " " + verb;
        if (output) *output = clients;
        return outcomes.value(verb, Outcome::Confirmed);
    }
};
struct Processes : pet::platform::ProcessServices {
    QMap<qint64, QVector<qint64>> parents;
    QVector<pet::platform::ProcessInfo> clients, codexClients;
    QMap<qint64, QString> comm;
    QVector<qint64> ancestors(qint64 pid, int) const override { return parents.value(pid); }
    QStringList names(const QVector<qint64> &pids) const override {
        if (comm.isEmpty()) return {}; // Unreadable.
        QStringList list;
        for (const auto pid : pids) list << comm.value(pid);
        return list;
    }
    QVector<pet::platform::ProcessInfo> terminalClients(const QString &executable) const override {
        return executable == "herdr" ? clients : executable == "codex" ? codexClients : QVector<pet::platform::ProcessInfo>{};
    }
};
// A service with two fake backends, standing in for X11 then KWin.
struct Fixture {
    FocusService service;
    Backend *first, *second;
    explicit Fixture(Outcome a = Outcome::TargetNotFound, Outcome b = Outcome::Unsupported) {
        auto x = std::make_unique<Backend>("x11", a);
        auto k = std::make_unique<Backend>("kwin", b, "Wayland focus requires KDE Plasma 6.");
        first = x.get(); second = k.get();
        service.addBackend(std::move(x)); service.addBackend(std::move(k));
    }
};
}

class FocusTests : public QObject {
    Q_OBJECT
private slots:
    void backendFallbackAndRequests() {
        // X11 cannot find the window; KWin raises it and confirms.
        Fixture f(Outcome::TargetNotFound, Outcome::Confirmed);
        const HostContext host{"terminal", {30, 20}, {"x11", "77"}, {}};
        auto result = f.service.focus(host, "/work/web");
        QVERIFY(result.raised()); QCOMPARE(result.activation, Outcome::Confirmed); QCOMPARE(result.backend, QString("kwin"));
        QCOMPARE(result.selection, Outcome::Unsupported); // A generic terminal has no tab selection.
        QCOMPARE(f.first->requests.size(), 1); QCOMPARE(f.second->requests.size(), 1);
        QCOMPARE(f.first->requests[0].window, (pet::platform::WindowRef{"x11", "77"}));
        QCOMPARE(f.first->requests[0].pids, (QVector<qint64>{30, 20})); QCOMPARE(f.first->requests[0].project, QString("/work/web"));
        // A request X11 sends is Requested, and KWin is not consulted.
        Fixture x11(Outcome::Requested, Outcome::Confirmed);
        result = x11.service.focus(host, "/work/web");
        QCOMPARE(result.activation, Outcome::Requested); QCOMPARE(result.backend, QString("x11"));
        QVERIFY(x11.second->requests.isEmpty());
    }
    void activationFailures() {
        const HostContext host{"vscode", {30}, {}, {}};
        // Every backend unavailable: Unsupported, with what the user would need.
        Fixture none(Outcome::Unsupported, Outcome::Unsupported);
        auto result = none.service.focus(host, {});
        QVERIFY(!result.raised()); QCOMPARE(result.activation, Outcome::Unsupported);
        QCOMPARE(result.requirements, QStringList{"Wayland focus requires KDE Plasma 6."});
        // The most telling failure is reported; available backends' requirements are not.
        Fixture failed(Outcome::TargetNotFound, Outcome::Failed);
        result = failed.service.focus(host, {});
        QCOMPARE(result.activation, Outcome::Failed); QVERIFY(result.requirements.isEmpty());
        Fixture timeout(Outcome::TargetNotFound, Outcome::TimedOut);
        QCOMPARE(timeout.service.focus(host, {}).activation, Outcome::TimedOut);
        // No backend registered at all.
        FocusService empty;
        QCOMPARE(empty.focus(host, {}).activation, Outcome::Unsupported);
        // The explicit unsupported backend reports what it was given.
        FocusService unsupported;
        unsupported.addBackend(std::make_unique<pet::platform::unsupported::Desktop>("test", "Needs a test desktop."));
        result = unsupported.focus(host, {});
        QCOMPARE(result.activation, Outcome::Unsupported); QCOMPARE(result.requirements, QStringList{"Needs a test desktop."});
        QCOMPARE(unsupported.active(host, {}), ActiveState::Unknown);
        // No host, or a host this build does not know: nothing is attempted.
        Fixture f;
        QCOMPARE(f.service.focus({}, {}).activation, Outcome::MissingTarget);
        result = f.service.focus({"xterm", {30}, {}, {}}, {});
        QCOMPARE(result.selection, Outcome::Unsupported); QCOMPARE(result.activation, Outcome::Unsupported);
        QVERIFY(f.first->requests.isEmpty());
    }
    void selectionPolicies() {
        const QString konsoleTarget = "org.kde.konsole-1|/Windows/1|/Sessions/2";
        // Konsole: a failed tab selection still raises the window.
        Fixture f(Outcome::Requested);
        auto konsole = std::make_unique<Selector>("konsole");
        auto *selector = konsole.get(); selector->outcome = Outcome::Failed;
        f.service.addActivation(std::move(konsole));
        auto result = f.service.focus({"konsole", {30}, {}, konsoleTarget}, {});
        QCOMPARE(selector->selected, QStringList{konsoleTarget});
        QCOMPARE(result.selection, Outcome::Failed); QVERIFY(result.raised());
        // Selection-only success: the tab was selected, but no window was raised.
        selector->outcome = Outcome::Confirmed; f.first->outcome = Outcome::TargetNotFound;
        result = f.service.focus({"konsole", {30}, {}, konsoleTarget}, {});
        QCOMPARE(result.selection, Outcome::Confirmed); QVERIFY(!result.raised());
        QCOMPARE(result.activation, Outcome::TargetNotFound);
        // A malformed target is never handed to the adapter; the window is still raised from its hints.
        selector->selected.clear(); f.first->outcome = Outcome::Requested;
        result = f.service.focus({"konsole", {30}, {}, "org.kde.konsole-1|/Windows/1"}, {});
        QVERIFY(selector->selected.isEmpty()); QCOMPARE(result.selection, Outcome::MissingTarget); QVERIFY(result.raised());
        // An adapter that stops on failure: no window is tried.
        selector->raiseAnyway = false;
        for (const auto outcome : {Outcome::Failed, Outcome::TimedOut, Outcome::Unsupported}) {
            selector->outcome = outcome; f.first->requests.clear();
            result = f.service.focus({"konsole", {30}, {}, konsoleTarget}, {});
            QCOMPARE(result.selection, outcome); QCOMPARE(result.activation, Outcome::Skipped);
            QVERIFY(f.first->requests.isEmpty());
        }
        // ... but a missing or unfound target is not a failure to stop for.
        selector->outcome = Outcome::TargetNotFound;
        QVERIFY(f.service.focus({"konsole", {30}, {}, konsoleTarget}, {}).raised());
    }
    void tmuxSelectionAndClients() {
        const auto runner = std::make_shared<Runner>();
        const auto processes = std::make_shared<Processes>();
        processes->parents = {{100, {100, 50}}, {200, {200}}};
        Fixture f(Outcome::Requested);
        f.service.addActivation(pet::hosts::tmux::activation(runner, processes));
        const HostContext pane{"tmux", {900, 800}, {"x11", "5"}, "/tmp/tmux-1/default|%7"};
        // Window, then pane; the detached server's clients lead to the terminal windows.
        runner->clients = "100\n200\n\n";
        auto result = f.service.focus(pane, "/work/api");
        QCOMPARE(result.selection, Outcome::Confirmed); QVERIFY(result.raised());
        QCOMPARE(runner->commands.size(), 3);
        QCOMPARE(runner->commands[0].arguments, (QStringList{"-S", "/tmp/tmux-1/default", "select-window", "-t", "%7"}));
        QCOMPARE(runner->commands[1].arguments, (QStringList{"-S", "/tmp/tmux-1/default", "select-pane", "-t", "%7"}));
        QCOMPARE(runner->commands[2].arguments,
                 (QStringList{"-S", "/tmp/tmux-1/default", "list-clients", "-t", "%7", "-F", "#{client_pid}"}));
        QCOMPARE(f.first->requests[0].pids, (QVector<qint64>{100, 50, 200, 900, 800}));
        QCOMPARE(f.first->requests[0].window, pane.window);
        // A failed selection stops before later commands and any window.
        runner->commands.clear(); f.first->requests.clear();
        runner->outcomes["select-window"] = Outcome::Failed;
        result = f.service.focus(pane, {});
        QCOMPARE(runner->commands.size(), 1); QCOMPARE(result.selection, Outcome::Failed);
        QCOMPARE(result.activation, Outcome::Skipped); QVERIFY(f.first->requests.isEmpty());
        // tmux not installed stops too.
        runner->outcomes["select-window"] = Outcome::Unsupported;
        QCOMPARE(f.service.focus(pane, {}).activation, Outcome::Skipped);
        // Without clients, the pane's own hints remain.
        runner->outcomes.clear(); runner->commands.clear(); runner->clients.clear();
        runner->outcomes["list-clients"] = Outcome::Failed;
        QVERIFY(f.service.focus(pane, {}).raised()); QCOMPARE(f.first->requests.last().pids, pane.pids);
        // A malformed target runs nothing and is still raised from its hints.
        runner->commands.clear();
        result = f.service.focus({"tmux", {900}, {}, "/tmp/s|%7; rm"}, {});
        QVERIFY(runner->commands.isEmpty()); QCOMPARE(result.selection, Outcome::MissingTarget); QVERIFY(result.raised());
        QCOMPARE(f.first->requests.last().pids, QVector<qint64>{900});
    }
    void herdrClientsFirst() {
        QStringList log;
        const auto runner = std::make_shared<Runner>(); runner->log = &log;
        const auto processes = std::make_shared<Processes>();
        auto client = [](qint64 pid, QString socket, bool konsole) {
            QProcessEnvironment env; env.insert("HERDR_SOCKET_PATH", socket);
            if (konsole) {
                env.insert("KONSOLE_DBUS_SERVICE", "org.kde.konsole-9"); env.insert("KONSOLE_DBUS_WINDOW", "/Windows/1");
                env.insert("KONSOLE_DBUS_SESSION", QString("/Sessions/%1").arg(pid));
            }
            return pet::platform::ProcessInfo{pid, {}, env};
        };
        processes->clients = {client(40, "/run/other.sock", true), client(41, "/run/h.sock", true), client(42, "/run/./h.sock", false)};
        processes->parents = {{41, {41, 4}}, {42, {42, 5}}};
        Fixture f(Outcome::TargetNotFound, Outcome::Failed);
        f.first->log = &log; f.second->log = &log;
        auto konsole = std::make_unique<Selector>("konsole"); konsole->log = &log;
        f.service.addActivation(std::move(konsole));
        f.service.addActivation(pet::hosts::herdr::activation(runner, processes));
        const HostContext pane{"herdr", {700}, {}, "t_2|p_3|/run/h.sock"};
        auto result = f.service.focus(pane, {});
        // Tab and pane first; then each client of this socket in its Konsole tab, then the pane's own hints.
        QCOMPARE(log, (QStringList{"herdr tab", "herdr agent",
                                   "konsole select org.kde.konsole-9|/Windows/1|/Sessions/41", "x11:41,4", "kwin:41,4",
                                   "x11:42,5", "kwin:42,5",
                                   "x11:700", "kwin:700"}));
        QCOMPARE(runner->commands[0].environment.value("HERDR_SOCKET_PATH"), QString("/run/h.sock"));
        QCOMPARE(result.activation, Outcome::Failed); QVERIFY(!result.raised());
        // The first client raised wins.
        log.clear(); f.second->outcome = Outcome::Confirmed;
        result = f.service.focus(pane, {});
        QVERIFY(result.raised()); QCOMPARE(log.last(), QString("kwin:41,4"));
        // A target without a socket cannot identify its clients: only the pane's own hints.
        log.clear(); f.second->outcome = Outcome::Failed;
        f.service.focus({"herdr", {700}, {}, "|p_3|"}, {});
        QCOMPARE(log, (QStringList{"herdr agent", "x11:700", "kwin:700"}));
    }
    void herdrLocatesAgentBehindSharedDaemon() {
        // Codex runs hooks from a daemon outside the pane, so the hook saw a bare terminal or the pane that
        // started the daemon. The pane is found among herdr's agents; focus never breaks a tie.
        struct A { QString agent, cwd, pane; bool focused = false; QString session = {}; QString tab = {}; };
        auto agents = [](QList<A> list) {
            QJsonArray array;
            for (const auto &a : list) {
                QJsonObject o{{"agent", a.agent}, {"cwd", a.cwd}, {"pane_id", a.pane},
                              {"tab_id", a.tab.isEmpty() ? a.pane.section(':', 0, 0) + ":t1" : a.tab}, {"focused", a.focused}};
                if (!a.session.isEmpty()) o["agent_session"] = a.session;
                array.append(o);
            }
            return QJsonDocument(QJsonObject{{"result", QJsonObject{{"agents", array}, {"type", "agent_list"}}}}).toJson(QJsonDocument::Compact);
        };
        using pet::hosts::Resolution;
        const HostContext daemon{"terminal", {900, 1}, {}, {}};
        const auto setup = [&](Fixture &f, const std::shared_ptr<Runner> &runner) {
            f.service.addActivation(pet::hosts::herdr::activation(runner, std::make_shared<Processes>()));
            f.service.addLocator(pet::hosts::herdr::locator(runner, "/run/h.sock"));
        };
        {   // The Claude pane in the same directory is not the Codex session.
            const auto runner = std::make_shared<Runner>();
            runner->clients = agents({{"claude", "/work/web", "w1:pA"}, {"codex", "/work/web", "w1:p8"}, {"codex", "/work/api", "w1:p5"}});
            Fixture f(Outcome::TargetNotFound, Outcome::Confirmed); setup(f, runner);
            const auto result = f.service.focus(daemon, "/work/web", "codex", "s-1");
            QVERIFY(result.raised()); QCOMPARE(result.resolution, Resolution::Resolved);
            QCOMPARE(runner->commands.size(), 3);
            QCOMPARE(runner->commands[0].arguments, (QStringList{"agent", "list"}));
            QCOMPARE(runner->commands[1].arguments, (QStringList{"tab", "focus", "w1:t1"}));
            QCOMPARE(runner->commands[2].arguments, (QStringList{"agent", "focus", "w1:p8"}));
            QCOMPARE(runner->commands[2].environment.value("HERDR_SOCKET_PATH"), QString("/run/h.sock"));
            // The daemon's own ancestry leads to the terminal that started it: never raised for this pane.
            QVERIFY(f.first->requests.last().pids.isEmpty());
        }
        {   // Several in the project: the focused one is not assumed to be this session.
            const auto runner = std::make_shared<Runner>();
            runner->clients = agents({{"codex", "/work/web", "w1:p3"}, {"codex", "/work/web", "w1:p8", true}});
            Fixture f(Outcome::TargetNotFound, Outcome::Confirmed); setup(f, runner);
            const auto result = f.service.focus(daemon, "/work/web", "codex", "s-1");
            QCOMPARE(result.resolution, Resolution::Ambiguous); QVERIFY(!result.raised());
            QCOMPARE(result.selection, Outcome::Skipped);
            QCOMPARE(runner->commands.size(), 1); QVERIFY(f.first->requests.isEmpty()); // Only the lookup; nothing raised.
        }
        {   // A session herdr names natively wins, focused or not; an agent naming another session is not a candidate.
            const auto runner = std::make_shared<Runner>();
            runner->clients = agents({{"codex", "/work/web", "w1:p3", true, "s-other"}, {"codex", "/work/web", "w1:p8", false, "s-1"},
                                      {"codex", "/work/web", "w1:p9"}});
            Fixture f(Outcome::TargetNotFound, Outcome::Confirmed); setup(f, runner);
            QCOMPARE(f.service.focus(daemon, "/work/web", "codex", "s-1").resolution, Resolution::Resolved);
            QCOMPARE(runner->commands.last().arguments, (QStringList{"agent", "focus", "w1:p8"}));
            // Without its own reference, the one unnamed agent is the only candidate.
            runner->commands.clear();
            QCOMPARE(f.service.focus(daemon, "/work/web", "codex", "s-2").resolution, Resolution::Resolved);
            QCOMPARE(runner->commands.last().arguments, (QStringList{"agent", "focus", "w1:p9"}));
            // Two panes claiming one session are duplicate registrations: nothing is guessed.
            runner->clients = agents({{"codex", "/work/web", "w1:p3", false, "s-1"}, {"codex", "/work/web", "w1:p8", false, "s-1"}});
            runner->commands.clear();
            QCOMPARE(f.service.focus(daemon, "/work/web", "codex", "s-1").resolution, Resolution::Ambiguous);
            QCOMPARE(runner->commands.size(), 1);
        }
        {   // Herdr 0.9 names the session as an object; Codex's value is the session tree's root thread.
            const auto runner = std::make_shared<Runner>();
            auto named = [](const QString &pane, const QString &session) {
                return QJsonObject{{"agent", "codex"}, {"cwd", "/work/web"}, {"pane_id", pane}, {"tab_id", "w1:t1"},
                                   {"agent_session", QJsonObject{{"agent", "codex"}, {"kind", "id"}, {"source", "herdr:codex"}, {"value", session}}}};
            };
            runner->clients = QJsonDocument(QJsonObject{{"result", QJsonObject{{"agents", QJsonArray{named("w1:p3", "root-a"), named("w1:p8", "root-b")}}}}})
                                  .toJson(QJsonDocument::Compact);
            Fixture f(Outcome::TargetNotFound, Outcome::Confirmed); setup(f, runner);
            QCOMPARE(f.service.focus(daemon, "/work/web", "codex", "root-b").resolution, Resolution::Resolved);
            QCOMPARE(runner->commands.last().arguments, (QStringList{"agent", "focus", "w1:p8"}));
            // A subagent's own thread is named nowhere: Open asks for the root (Monitor::focusSession).
            runner->commands.clear();
            f.service.focus(daemon, "/work/web", "codex", "child-of-b");
            QCOMPARE(runner->commands.size(), 1); // Only the lookup: no pane is selected for it.
        }
        {   // The reported case: the daemon inherited Project B's pane; the session runs in Project A.
            const auto runner = std::make_shared<Runner>();
            runner->clients = agents({{"codex", "/work/api", "w2:pB"}, {"codex", "/work/web", "w1:p8"}});
            Fixture f(Outcome::TargetNotFound, Outcome::Confirmed); setup(f, runner);
            const HostContext inherited{"herdr", {900, 1}, {"x11", "55"}, "w2:t4|w2:pB|/run/h.sock"};
            auto result = f.service.focus(inherited, "/work/web", "codex", "s-1");
            QCOMPARE(result.resolution, Resolution::Resolved); QVERIFY(result.raised());
            QCOMPARE(runner->commands[1].arguments, (QStringList{"tab", "focus", "w1:t1"}));
            QCOMPARE(runner->commands[2].arguments, (QStringList{"agent", "focus", "w1:p8"}));
            QVERIFY(f.first->requests.last().pids.isEmpty()); QVERIFY(f.first->requests.last().window.isNull());
            // Several Project A sessions: neither Project B nor a guess.
            runner->clients = agents({{"codex", "/work/api", "w2:pB", true}, {"codex", "/work/web", "w1:p8"}, {"codex", "/work/web", "w1:p9"}});
            runner->commands.clear(); f.first->requests.clear();
            result = f.service.focus(inherited, "/work/web", "codex", "s-1");
            QCOMPARE(result.resolution, Resolution::Ambiguous); QCOMPARE(runner->commands.size(), 1); QVERIFY(f.first->requests.isEmpty());
            // No Project A session left: the inherited pane is stale, and nothing else is opened.
            runner->clients = agents({{"codex", "/work/api", "w2:pB"}});
            runner->commands.clear();
            result = f.service.focus(inherited, "/work/web", "codex", "s-1");
            QCOMPARE(result.resolution, Resolution::Stale); QCOMPARE(runner->commands.size(), 1); QVERIFY(f.first->requests.isEmpty());
            // A closed (or never listed) pane is stale too, for a provider whose capture is not trusted.
            runner->clients = agents({});
            runner->commands.clear();
            QCOMPARE(f.service.focus(inherited, "/work/web", "codex", "s-1").resolution, Resolution::Stale);
            // Herdr unreachable: an untrusted pane is not selected on its word alone.
            runner->outcomes["agent"] = Outcome::Failed; runner->commands.clear();
            result = f.service.focus(inherited, "/work/web", "codex", "s-1");
            QCOMPARE(result.resolution, Resolution::Unavailable); QCOMPARE(runner->commands.size(), 1); QVERIFY(f.first->requests.isEmpty());
        }
        {   // Claude runs hooks in its pane, so its capture is trusted: kept among same-project panes, its tab refreshed.
            const auto runner = std::make_shared<Runner>();
            runner->clients = agents({{"claude", "/work/web", "w1:p3", true}, {"claude", "/work/web", "w1:p8", false, {}, "w3:t9"}});
            Fixture f(Outcome::TargetNotFound, Outcome::Confirmed); setup(f, runner);
            const HostContext pane{"herdr", {700}, {}, "w1:t1|w1:p8|/run/named.sock"};
            auto result = f.service.focus(pane, "/work/web", "claude", "c-1");
            QCOMPARE(result.resolution, Resolution::Resolved);
            QCOMPARE(runner->commands[0].environment.value("HERDR_SOCKET_PATH"), QString("/run/named.sock")); // Its own server.
            QCOMPARE(runner->commands[1].arguments, (QStringList{"tab", "focus", "w3:t9"}));
            QCOMPARE(runner->commands[2].arguments, (QStringList{"agent", "focus", "w1:p8"}));
            QCOMPARE(f.first->requests.last().pids, QVector<qint64>{700});
            // Unlisted, or herdr unreachable: the captured pane is used as before.
            runner->clients = agents({}); runner->commands.clear();
            QCOMPARE(f.service.focus(pane, "/work/web", "claude", "c-1").resolution, Resolution::Captured);
            QCOMPARE(runner->commands.last().arguments, (QStringList{"agent", "focus", "w1:p8"}));
            runner->outcomes["agent"] = Outcome::Failed; runner->commands.clear();
            QCOMPARE(f.service.focus(pane, "/work/web", "claude", "c-1").resolution, Resolution::Captured);
            QCOMPARE(runner->commands.size(), 3); // The failed lookup, the tab, then the failed pane focus.
            // The pane now names another session: it is stale, and the one other candidate is this session.
            runner->outcomes.clear(); runner->commands.clear();
            runner->clients = agents({{"claude", "/work/web", "w1:p3", true}, {"claude", "/work/web", "w1:p8", false, "c-2"}});
            QCOMPARE(f.service.focus(pane, "/work/web", "claude", "c-1").resolution, Resolution::Resolved); // p3 is the only candidate.
            QCOMPARE(runner->commands.last().arguments, (QStringList{"agent", "focus", "w1:p3"}));
        }
        {   // Nothing to look up: another host or no provider. A bare terminal herdr does not run, or cannot ask, stays.
            const auto runner = std::make_shared<Runner>();
            runner->clients = agents({{"codex", "/work/web", "w1:p8", true}});
            Fixture f(Outcome::TargetNotFound, Outcome::Confirmed); setup(f, runner);
            QCOMPARE(f.service.focus(daemon, "/work/web", {}).resolution, Resolution::Captured);
            QCOMPARE(f.service.focus({"tmux", {900}, {}, "/s|%1"}, "/work/web", "codex").resolution, Resolution::Captured);
            QVERIFY(runner->commands.isEmpty());
            runner->commands.clear();
            auto result = f.service.focus(daemon, "/elsewhere", "codex", "s-1");
            QCOMPARE(result.resolution, Resolution::Captured); QVERIFY(result.raised());
            QCOMPARE(runner->commands.size(), 1); // Only the lookup; no pane matches.
            runner->commands.clear(); runner->outcomes["agent"] = Outcome::Failed;
            result = f.service.focus(daemon, "/work/web", "codex", "s-1");
            QCOMPARE(result.resolution, Resolution::Captured); QVERIFY(result.raised());
            QCOMPARE(f.first->requests.last().pids, daemon.pids);
        }
    }
    void herdrClientCaptureUsesNames() {
        // A herdr client in a VS Code terminal: VS Code was launched from a terminal, so it inherited $WINDOWID.
        const auto runner = std::make_shared<Runner>();
        const auto processes = std::make_shared<Processes>();
        QProcessEnvironment env;
        env.insert("HERDR_SOCKET_PATH", "/run/h.sock"); env.insert("TERM_PROGRAM", "vscode"); env.insert("WINDOWID", "77");
        env.insert("TMUX", "/tmp/t,1,0"); env.insert("TMUX_PANE", "%1"); // Also inherited: no tmux among its ancestors.
        processes->clients = {{41, {}, env}};
        processes->parents = {{41, {41, 30}}};
        processes->comm = {{41, "herdr"}, {30, "code"}};
        Fixture f(Outcome::Failed, Outcome::Failed);
        f.service.addActivation(pet::hosts::herdr::activation(runner, processes));
        f.service.focus({"herdr", {700}, {}, "|p_3|/run/h.sock"}, {});
        QCOMPARE(f.first->requests.size(), 2);
        QCOMPARE(f.first->requests[0].pids, (QVector<qint64>{41, 30})); QVERIFY(f.first->requests[0].window.isNull());
        // Unreadable names keep what the environment says, as before.
        processes->comm.clear(); f.first->requests.clear();
        f.service.focus({"herdr", {700}, {}, "|p_3|/run/h.sock"}, {});
        QCOMPARE(f.first->requests[0].window, (pet::platform::WindowRef{"x11", "77"})); // Detected as tmux.
    }
    void daemonClientLocatesSessionTerminal() {
        // Codex hooks ran in the shared daemon, which a herdr pane started; the session's own client
        // runs in Dolphin's terminal panel, and Dolphin itself was started from a herdr pane.
        using pet::hosts::Resolution;
        const HostContext daemon{"herdr", {900, 800}, {}, "w1:t1|w1:pR|/run/h.sock"};
        QProcessEnvironment panel;
        panel.insert("HERDR_PANE_ID", "w1:p1"); panel.insert("HERDR_TAB_ID", "w1:t1"); panel.insert("HERDR_SOCKET_PATH", "/run/h.sock");
        panel.insert("KONSOLE_DBUS_SERVICE", ":1.146"); panel.insert("KONSOLE_DBUS_SESSION", "/Sessions/1");
        QProcessEnvironment pane;
        pane.insert("HERDR_PANE_ID", "w1:p8"); pane.insert("HERDR_TAB_ID", "w1:t1"); pane.insert("HERDR_SOCKET_PATH", "/run/h.sock");
        const auto tree = [](Processes &processes) {
            processes.parents = {{61, {61, 60, 50, 40, 30}}, {71, {71, 70, 30}}, {81, {81, 80}}};
            processes.comm = {{61, "codex"}, {60, "bash"}, {50, "dolphin"}, {40, "bash"}, {30, "herdr"},
                              {71, "codex"}, {70, "bash"}, {81, "codex"}, {80, "bash"}};
        };
        const auto setup = [&](Fixture &f, const std::shared_ptr<Runner> &runner, const std::shared_ptr<Processes> &processes) {
            tree(*processes);
            f.service.addActivation(pet::hosts::herdr::activation(runner, processes));
            f.service.addLocator(pet::hosts::daemon_clients::locator(processes));
            f.service.addLocator(pet::hosts::herdr::locator(runner, "/run/h.sock"));
        };
        {   // The one client in the project is the session's: Dolphin's window is raised, herdr is not asked.
            const auto runner = std::make_shared<Runner>(); const auto processes = std::make_shared<Processes>();
            processes->codexClients = {{61, {}, panel, "/work/logo"}, {71, {"resume", "s-0"}, pane, "/work/web"}};
            Fixture f(Outcome::TargetNotFound, Outcome::Confirmed); setup(f, runner, processes);
            const auto result = f.service.focus(daemon, "/work/logo/", "codex", "s-1");
            QCOMPARE(result.resolution, Resolution::Resolved); QVERIFY(result.raised());
            QCOMPARE(result.selection, Outcome::Unsupported); // No Konsole adapter in this fixture; still raised.
            QVERIFY(runner->commands.isEmpty());
            QCOMPARE(f.second->requests.last().pids, (QVector<qint64>{61, 60, 50, 40, 30}));
        }
        {   // A client inside herdr in the project: herdr knows which pane runs the session.
            const auto runner = std::make_shared<Runner>(); const auto processes = std::make_shared<Processes>();
            processes->codexClients = {{61, {}, panel, "/work/web"}, {71, {}, pane, "/work/web"}};
            Fixture f(Outcome::TargetNotFound, Outcome::Confirmed); setup(f, runner, processes);
            f.service.focus(daemon, "/work/web", "codex", "s-1");
            QVERIFY(!runner->commands.isEmpty());
            QCOMPARE(runner->commands[0].arguments, (QStringList{"agent", "list"}));
        }
        {   // Two clients outside herdr in the project: focus never breaks the tie.
            const auto runner = std::make_shared<Runner>(); const auto processes = std::make_shared<Processes>();
            processes->codexClients = {{61, {}, panel, "/work/logo"}, {81, {}, {}, "/work/logo"}};
            Fixture f(Outcome::TargetNotFound, Outcome::Confirmed); setup(f, runner, processes);
            const auto result = f.service.focus(daemon, "/work/logo", "codex", "s-1");
            QCOMPARE(result.resolution, Resolution::Ambiguous); QVERIFY(!result.raised());
            QVERIFY(runner->commands.isEmpty()); QVERIFY(f.first->requests.isEmpty());
        }
        {   // No client in the project, another provider or no project: the next locator decides, as before.
            const auto processes = std::make_shared<Processes>();
            processes->codexClients = {{61, {}, panel, "/work/logo"}};
            tree(*processes);
            const auto locator = pet::hosts::daemon_clients::locator(processes);
            QCOMPARE(locator->locate(daemon, {"codex", "/work/api", "s-1"}).resolution, Resolution::Captured);
            QCOMPARE(locator->locate(daemon, {"claude", "/work/logo", "s-1"}).resolution, Resolution::Captured);
            QCOMPARE(locator->locate(daemon, {"codex", {}, "s-1"}).resolution, Resolution::Captured);
            QCOMPARE(locator->locate(daemon, {"codex", "/work/logo", "s-1"}).resolution, Resolution::Resolved);
        }
    }
    void activeObservation() {
        Fixture f;
        f.first->state = ActiveState::Unknown; f.second->state = ActiveState::Active;
        // A backend that cannot observe defers to the next.
        QCOMPARE(f.service.active({"vscode", {30}, {}, {}}, "/work/web"), ActiveState::Active);
        QCOMPARE(f.first->requests.last().project, QString("/work/web"));
        f.first->state = ActiveState::Inactive;
        QCOMPARE(f.service.active({"vscode", {30}, {}, {}}, {}), ActiveState::Inactive);
        f.first->state = f.second->state = ActiveState::Unknown;
        QCOMPARE(f.service.active({"terminal", {30}, {}, {}}, {}), ActiveState::Unknown);
        // A multiplexer's window may show another pane: never evidence the session is in view.
        f.first->state = ActiveState::Active;
        const auto runner = std::make_shared<Runner>(); const auto processes = std::make_shared<Processes>();
        f.service.addActivation(pet::hosts::tmux::activation(runner, processes));
        f.service.addActivation(pet::hosts::herdr::activation(runner, processes));
        QCOMPARE(f.service.active({"tmux", {30}, {}, "/s|%1"}, {}), ActiveState::Unknown);
        QCOMPARE(f.service.active({"herdr", {30}, {}, "|p|"}, {}), ActiveState::Unknown);
        QVERIFY(runner->commands.isEmpty()); // Observation never selects anything.
        QCOMPARE(f.service.active({}, {}), ActiveState::Unknown);
        QCOMPARE(f.service.active({"konsole", {30}, {}, {}}, {}), ActiveState::Active);
    }
    void testAdapterRegistration() {
        // A new host registers its capture and activation; the focus service needs no change.
        pet::hosts::Registry registry;
        registry.add({"test-term", "Test Term",
                      [](const QProcessEnvironment &env, const QVector<qint64> &, QString &target) {
                          target = env.value("TEST_TERM_TAB"); return !target.isEmpty();
                      },
                      [](const QString &target) { return target.startsWith("tab-"); }});
        FocusService service(registry);
        auto adapter = std::make_unique<Selector>("test-term");
        auto *selector = adapter.get();
        service.addActivation(std::move(adapter));
        service.addBackend(std::make_unique<Backend>("test-desktop", Outcome::Confirmed));
        QProcessEnvironment env; env.insert("TEST_TERM_TAB", "tab-4");
        const auto result = service.focus(registry.capture(env, {12}), {});
        QCOMPARE(selector->selected, QStringList{"tab-4"}); QVERIFY(result.raised());
        QCOMPARE(result.backend, QString("test-desktop"));
        // The same registration crosses v1 parsing and the unchanged session reducer.
        auto wire = pet::hosts::toV1(registry.capture(env, {12}));
        wire.insert("version", 1); wire.insert("provider", "claude");
        wire.insert("session_id", "registered-host"); wire.insert("event_id", "one");
        wire.insert("kind", "session_start"); wire.insert("timestamp_ms", 1700000000000LL);
        pet::Event event; QString error;
        const auto bytes = QJsonDocument(wire).toJson();
        QVERIFY(!pet::Event::parse(bytes, event, error)); // Built-in registry rejects unknown IDs.
        QVERIFY2(pet::Event::parse(bytes, event, error, registry), qPrintable(error));
        pet::Sessions sessions;
        QVERIFY(sessions.apply(event, event.timestamp));
        QCOMPARE(sessions.records().first().host.adapter, QString("test-term"));
        QVERIFY(service.focus(sessions.records().first().host, {}).raised());
        // Built-in hosts are unknown to this registry.
        QCOMPARE(service.focus({"konsole", {12}, {}, {}}, {}).activation, Outcome::Unsupported);
    }
#ifdef PET_TEST_POSIX
    void posixCommandRunner() {
        pet::platform::PosixCommandRunner runner;
        QCOMPARE(runner.run({"agent-pet-no-such-program", {}, {}}), Outcome::Unsupported);
        QCOMPARE(runner.run({"true", {}, {}}), Outcome::Confirmed);
        QCOMPARE(runner.run({"false", {}, {}}), Outcome::Failed);
        QByteArray output;
        QCOMPARE(runner.run({"sh", {"-c", "printf '%s' \"$AGENT_PET_TEST\""}, {{"AGENT_PET_TEST", "41\n42"}}}, &output),
                 Outcome::Confirmed);
        QCOMPARE(output, QByteArray("41\n42"));
        QElapsedTimer elapsed; elapsed.start();
        QCOMPARE(runner.run({"sleep", {"10"}, {}}), Outcome::TimedOut);
        QVERIFY(elapsed.elapsed() < 5000);
    }
#endif
};
QTEST_GUILESS_MAIN(FocusTests)
#include "focus_tests.moc"
