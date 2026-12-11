#include "sessions/alerts.h"
#include "hosts/adapters/generic.h"
#include "hosts/adapters/herdr.h"
#include "hosts/adapters/konsole.h"
#include "hosts/adapters/tmux.h"
#include "platform/desktop/window_match.h"
#ifdef PET_TEST_NATIVE
#include "platform/headless.h"
#endif
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QTest>

namespace {
// The hook's v1 host fields for an environment, ancestors and their names (none: unreadable).
QJsonObject capture(const QProcessEnvironment &env, const QVector<qint64> &ancestors, const QStringList &names = {}) {
    return pet::hosts::toV1(pet::hosts::Registry::builtin().capture(env, ancestors, names));
}
// Pane selection commands for a v1 host and target; none when it is malformed or has none.
QVector<pet::platform::Command> selection(const QString &host, const QString &target) {
    using namespace pet::hosts;
    if (tmux::Target t; host == tmux::id && tmux::decode(target, t)) return tmux::selectCommands(t);
    if (herdr::Target t; host == herdr::id && herdr::decode(target, t)) return herdr::selectCommands(t);
    return {};
}
QString label(const QString &host) { return pet::hosts::Registry::builtin().label(host); }
// $WINDOWID names an X11 window, sent as host_window only where X11 is the native backend
// (on Windows host_window is the console's HWND).
QString x11Wire(const QString &id) {
    return QString(pet::platform::nativeWindowBackend) == pet::platform::x11Backend ? id : QString();
}
}

class AlertTests : public QObject {
    Q_OBJECT
    const qint64 now = 1700000000000;
    qint64 seq = 0;
    pet::Event event(QString provider, QString session, QString kind, QString project = {}, QString reason = {}) {
        ++seq; return {provider, session, QString::number(seq), kind, {}, {}, project, {}, now + seq, reason};
    }
    bool apply(pet::Sessions &state, const pet::Event &e) { return state.apply(e, now + seq); }
private slots:
    void backgroundWaitingIsQuietAndListed() {
        pet::Sessions s;
        auto stop = event("claude", "waiting", "turn_finished"); stop.waiting = true;
        QVERIFY(apply(s, stop)); QVERIFY(s.pending().isEmpty());
        QVERIFY(apply(s, event("claude", "waiting", "attention", {}, "input")));
        QVERIFY(s.pending().isEmpty()); QCOMPARE(s.unresolvedAttention(), 0);
        QVERIFY(apply(s, event("claude", "finished", "turn_finished")));
        QVERIFY(apply(s, event("claude", "idle", "session_start")));
        QVERIFY(apply(s, event("claude", "thinking", "prompt")));
        const auto rows = pet::sessionRows(s, now + seq);
        QCOMPARE(rows.size(), 4);
        QCOMPARE(rows[0].state, QString("thinking"));
        QCOMPARE(rows[1].state, QString("waiting")); QCOMPARE(rows[1].status, QString("Waiting"));
        QCOMPARE(rows[2].state, QString("turn-finished")); QCOMPARE(rows[3].state, QString("idle"));
    }
    void reasonValidation() {
        pet::Event e; QString error;
        QJsonObject o{{"version", 1}, {"provider", "claude"}, {"session_id", "s"}, {"event_id", "1"},
                      {"kind", "attention"}, {"timestamp_ms", 1700000000000.0}, {"reason", "approval"}};
        QVERIFY2(pet::Event::parse(QJsonDocument(o).toJson(), e, error), qPrintable(error)); QCOMPARE(e.reason, "approval");
        o["reason"] = "input"; QVERIFY(pet::Event::parse(QJsonDocument(o).toJson(), e, error));
        o["reason"] = "other"; QVERIFY(!pet::Event::parse(QJsonDocument(o).toJson(), e, error));
        o["reason"] = "approval"; o["kind"] = "error"; QVERIFY(!pet::Event::parse(QJsonDocument(o).toJson(), e, error));
        o["kind"] = "turn_failed"; QVERIFY(!pet::Event::parse(QJsonDocument(o).toJson(), e, error));
        for (const auto *reason : {"limit", "billing"}) {
            o["reason"] = reason; QVERIFY2(pet::Event::parse(QJsonDocument(o).toJson(), e, error), qPrintable(error));
            o["kind"] = "error"; QVERIFY(!pet::Event::parse(QJsonDocument(o).toJson(), e, error));
            o["kind"] = "turn_failed";
        }
        o.remove("reason"); QVERIFY(pet::Event::parse(QJsonDocument(o).toJson(), e, error));
        o["tool_id"] = "call"; QVERIFY(!pet::Event::parse(QJsonDocument(o).toJson(), e, error)); // A turn, not a tool.
    }
    void quotaAlertsStayUntilWorkResumes() {
        pet::Sessions state; pet::AlertQueue queue;
        QVERIFY(apply(state, event("claude", "done", "turn_finished")));
        QVERIFY(apply(state, event("claude", "tool", "error")));
        QVERIFY(apply(state, event("claude", "limit", "turn_failed", "/work/api", "limit")));
        QVERIFY(apply(state, event("claude", "credits", "turn_failed", "/work/web", "billing")));
        QVERIFY(apply(state, event("claude", "flaky", "turn_failed")));
        QVERIFY(apply(state, event("claude", "asking", "attention", {}, "input")));
        const auto pending = state.pending();
        QStringList kinds; for (const auto &a : pending) kinds << a.kind;
        QCOMPARE(kinds, QStringList({"attention", "exhausted", "exhausted", "error", "error", "turn_finished"}));
        QCOMPARE(pet::alertTitle(pending[1]), "Usage limit reached");
        QCOMPARE(pet::alertTitle(pending[2]), "Out of credits");
        QCOMPARE(pet::alertTitle(pending[3]), "Tool error");
        QCOMPARE(pet::alertTitle(pending[4]), "Turn failed");
        QVERIFY(pet::AlertQueue::rank("exhausted") < pet::AlertQueue::rank("error"));
        QVERIFY(pet::AlertQueue::rank("attention") < pet::AlertQueue::rank("exhausted"));
        // Reports fade; quota stops stay until their session works again.
        state.expire(now + seq + pet::Sessions::errorAlertMs);
        kinds.clear(); for (const auto &a : state.pending()) kinds << a.kind;
        QCOMPARE(kinds, QStringList({"attention", "exhausted", "exhausted"}));
        QVERIFY(apply(state, event("claude", "limit", "prompt")));
        QCOMPARE(state.pending().size(), 2); QCOMPARE(state.pending()[1].id, "credits");
        const auto rows = pet::sessionRows(state, now + seq);
        QCOMPARE(rows[0].status, "Needs input"); QCOMPARE(rows[1].status, "Out of credits");
        QCOMPARE(rows[1].state, "exhausted");
    }
    void concurrentIdentityAndPriority() {
        pet::Sessions state; pet::AlertQueue queue;
        QVERIFY(apply(state, event("claude", "b72c1111", "turn_finished", "/work/abc-web")));
        QVERIFY(apply(state, event("claude", "b72c2222", "error", "/personal/abc-web")));
        QVERIFY(apply(state, event("codex", "b72c1111", "attention", "/work/api", "approval")));
        const auto pending = state.pending(); queue.sync(pending);
        QCOMPARE(pending.size(), 3); QCOMPARE(queue.more(), 2);
        auto text = pet::describe(*queue.current(), pending);
        QCOMPARE(text.title, "Needs approval"); QCOMPARE(text.label, "api · Codex · b72c"); QCOMPARE(text.tooltip, "/work/api");
        queue.next(); text = pet::describe(*queue.current(), pending);
        QCOMPARE(text.title, "Tool error"); QCOMPARE(text.label, "abc-web (personal) · Claude Code · b72c2");
        queue.next(); text = pet::describe(*queue.current(), pending);
        QCOMPARE(text.title, "Turn finished"); QCOMPARE(text.label, "abc-web (work) · Claude Code · b72c1");
        queue.next(); QCOMPARE(queue.current()->kind, "attention"); // Next wraps around.
        QCOMPARE(state.aggregate(now), "attention");
    }
    void labelsWithoutAmbiguity() {
        QVector<pet::Alert> context{{"k1", "attention", "/a/web/", "claude", "abcdef", {}}, {"k2", "error", "/a/web", "claude", "x", {}}};
        QCOMPARE(pet::projectName("/a/web/", context), "web");
        QCOMPARE(pet::projectName({}, context), "Unknown project");
        QCOMPARE(pet::shortSessionId("claude", "ab", context), "ab");
        QCOMPARE(pet::shortSessionId("claude", "abcdef", context), "abcd");
        const auto text = pet::describe({"k", "attention", {}, "claude", "s1", {}}, {});
        QCOMPARE(text.title, "Needs attention"); QCOMPARE(text.tooltip, "Project path unavailable for this session");
        QCOMPARE(pet::describe({"k", "attention", "/p", "claude", "s1", "input"}, {}).title, "Needs input");
    }
    void newAlertsPreemptButNextIsKept() {
        pet::Sessions state; pet::AlertQueue queue;
        QVERIFY(apply(state, event("claude", "one", "turn_finished")));
        QVERIFY(apply(state, event("claude", "two", "turn_finished")));
        queue.sync(state.pending()); QCOMPARE(queue.current()->id, "one");
        queue.next(); queue.sync(state.pending()); QCOMPARE(queue.current()->id, "two");
        QVERIFY(apply(state, event("claude", "three", "turn_finished")));
        queue.sync(state.pending()); QCOMPARE(queue.current()->id, "two"); // Equal priority does not take over.
        QVERIFY(apply(state, event("codex", "four", "attention", {}, "input")));
        queue.sync(state.pending()); QCOMPARE(queue.current()->id, "four");
        queue.next(); queue.sync(state.pending()); QCOMPARE(queue.current()->id, "one");
        queue.sync(state.pending()); QCOMPARE(queue.current()->id, "one"); // Old attention does not snap back.
    }
    void dismissalKeepsAttention() {
        pet::Sessions state; pet::AlertQueue queue;
        QVERIFY(apply(state, event("claude", "s", "attention", "/p", "approval")));
        QVERIFY(apply(state, event("claude", "s", "attention", "/p", "approval")));
        queue.sync(state.pending());
        QCOMPARE(queue.current()->count, 2); QCOMPARE(pet::describe(*queue.current(), state.pending()).title, "Needs approval (×2)");
        queue.dismiss(state);
        QVERIFY(queue.empty()); QVERIFY(!queue.current());
        QCOMPARE(state.unresolvedAttention(), 1); QCOMPARE(state.aggregate(now), "attention");
        QVERIFY(apply(state, event("claude", "s", "prompt")));
        QCOMPARE(state.unresolvedAttention(), 0);
        QVERIFY(apply(state, event("claude", "s", "attention")));
        queue.sync(state.pending()); QCOMPARE(queue.current()->count, 1); // Fresh request, fresh alert.
    }
    void seenRequestsCalmDownUntilANewOne() {
        pet::Sessions state; pet::AlertQueue queue;
        const QString key = "claude" + QString(QChar(0x1f)) + "s";
        QVERIFY(!state.acknowledge(key)); // No session, nothing to see.
        auto withTool = [&](QString session, QString kind, QString tool, QString reason = {}) {
            auto e = event("claude", session, kind, "/p", reason); e.tool = tool; return e;
        };
        QVERIFY(apply(state, withTool("s", "tool_start", "t1")));
        QVERIFY(!state.acknowledge(key)); // Working is not a request.
        QVERIFY(apply(state, withTool("s", "attention", "t1", "approval")));
        QCOMPARE(state.unseenAttention(), 1); QCOMPARE(state.aggregate(now), "attention");
        // Seeing it keeps it open but drops its bubble and its urgency.
        QVERIFY(state.acknowledge(key)); QVERIFY(!state.acknowledge(key));
        QVERIFY(state.pending().isEmpty());
        QCOMPARE(state.unresolvedAttention(), 1); QCOMPARE(state.unseenAttention(), 0);
        QCOMPARE(state.aggregate(now), "attention-seen");
        QVERIFY(pet::sessionRows(state, now).first().status.endsWith(" · seen"));
        // Work in another session outranks it; background waiting does not.
        QVERIFY(apply(state, withTool("w", "tool_start", "x", {})));
        QCOMPARE(state.aggregate(now), "working");
        QVERIFY(apply(state, event("claude", "w", "turn_finished")));
        state.expire(now + seq + pet::Sessions::finishedAlertMs);
        QCOMPARE(state.aggregate(now), "attention-seen");
        // The same request reported again, without a tool or for its own tool, stays seen and raises no bubble.
        QVERIFY(apply(state, withTool("s", "attention", {}, "approval")));
        QVERIFY(apply(state, withTool("s", "attention", "t1", "approval")));
        QCOMPARE(state.unseenAttention(), 0);
        queue.sync(state.pending()); QVERIFY(queue.empty());
        // A request for another tool is new: urgent again, with a fresh bubble.
        QVERIFY(apply(state, withTool("s", "tool_start", "t2")));
        QVERIFY(apply(state, withTool("s", "attention", "t2", "approval")));
        QCOMPARE(state.unseenAttention(), 1); QCOMPARE(state.aggregate(now), "attention");
        queue.sync(state.pending()); QCOMPARE(queue.current()->count, 1);
        // Answering resolves it; the next request starts unseen.
        QVERIFY(state.acknowledge(key));
        QVERIFY(apply(state, withTool("s", "tool_end", "t2")));
        QCOMPARE(state.unresolvedAttention(), 0); QVERIFY(!state.records().value(key).acknowledged);
        QVERIFY(apply(state, event("claude", "s", "turn_finished")));
        QVERIFY(apply(state, event("claude", "s", "attention", "/p", "input")));
        QCOMPARE(state.unseenAttention(), 1); QCOMPARE(state.aggregate(now), "attention");
    }
    void dismissShowsFollowingAlert() {
        pet::Sessions state; pet::AlertQueue queue;
        for (const auto &id : {"a", "b", "c"}) QVERIFY(apply(state, event("claude", id, "turn_finished")));
        queue.sync(state.pending()); queue.next(); QCOMPARE(queue.current()->id, "b");
        queue.dismiss(state); QCOMPARE(queue.current()->id, "c"); QCOMPARE(queue.more(), 1);
        queue.dismiss(state); QCOMPARE(queue.current()->id, "a"); QCOMPARE(queue.more(), 0);
    }
    void missedLateAndEndedSessions() {
        pet::Sessions state; pet::AlertQueue queue;
        auto late = event("claude", "s", "attention", "/p"); // No session_start was observed.
        QVERIFY(apply(state, event("claude", "s", "prompt", "/p")));
        QVERIFY(!state.apply(late, now + seq)); // Older than the session's newest event.
        QVERIFY(state.pending().isEmpty());
        QVERIFY(apply(state, event("claude", "s", "turn_finished")));
        queue.sync(state.pending()); QCOMPARE(pet::describe(*queue.current(), state.pending()).label, "p · Claude Code · s");
        QVERIFY(apply(state, event("claude", "s", "session_end")));
        queue.sync(state.pending()); QVERIFY(!queue.current());
        QVERIFY(apply(state, event("codex", "x", "error")));
        state.expire(now + seq + pet::Sessions::expiryMs);
        queue.sync(state.pending()); QVERIFY(queue.empty());
    }
    void reportsFadeRequestsStay() {
        pet::Sessions state;
        QVERIFY(apply(state, event("claude", "a", "turn_finished")));
        QVERIFY(apply(state, event("claude", "b", "error")));
        QVERIFY(apply(state, event("claude", "c", "attention", {}, "input")));
        state.expire(now + seq + pet::Sessions::finishedAlertMs);
        QCOMPARE(state.pending().size(), 2);
        state.expire(now + seq + pet::Sessions::errorAlertMs);
        QCOMPARE(state.pending().size(), 1); QCOMPARE(state.pending().first().kind, "attention");
        QCOMPARE(state.unresolvedAttention(), 1);
    }
    void hostFieldsAndSessionRows() {
        pet::Event e; QString error;
        QJsonObject o{{"version", 1}, {"provider", "claude"}, {"session_id", "s"}, {"event_id", "1"}, {"kind", "prompt"},
                      {"timestamp_ms", 1700000000000.0}, {"host", "konsole"}, {"host_pids", "12,7"}, {"host_window", "8388617"},
                      {"host_target", "org.kde.konsole-12|/Windows/1|/Sessions/3"}};
        QVERIFY2(pet::Event::parse(QJsonDocument(o).toJson(), e, error), qPrintable(error));
        QCOMPARE(e.host, "konsole"); QCOMPARE(e.hostPids, "12,7"); QCOMPARE(e.hostWindow, "8388617");
        o["host"] = "xterm"; QVERIFY(!pet::Event::parse(QJsonDocument(o).toJson(), e, error));
        o["host"] = "terminal"; o["host_pids"] = "1;rm"; QVERIFY(!pet::Event::parse(QJsonDocument(o).toJson(), e, error));
        o["host_pids"] = "12"; o["host_window"] = "0x1"; QVERIFY(!pet::Event::parse(QJsonDocument(o).toJson(), e, error));

        pet::Sessions state;
        auto hosted = [&](QString id, QString kind, QString host, QString parent = {}) {
            auto ev = event("claude", id, kind, "/work/" + id); ev.host = host; ev.parent = parent; return ev;
        };
        QVERIFY(apply(state, hosted("idle", "turn_finished", "vscode")));
        QVERIFY(apply(state, hosted("busy", "prompt", "herdr")));
        QVERIFY(apply(state, hosted("main", "prompt", "konsole")));
        QVERIFY(apply(state, hosted("helper", "attention", "konsole", "main")));
        state.expire(now + seq + 5000); // The finished reaction returns to idle.
        const auto rows = pet::sessionRows(state, now + seq + 5000);
        QCOMPARE(rows.size(), 3); // The subagent folds into its parent.
        QCOMPARE(rows[0].name, "main"); QCOMPARE(rows[0].status, "Needs attention");
        QCOMPARE(rows[0].detail, "Claude Code · main · Konsole · 1 subagent");
        QCOMPARE(rows[1].name, "busy"); QCOMPARE(rows[1].status, "Thinking"); QVERIFY(rows[1].detail.endsWith("herdr"));
        QCOMPARE(rows[2].name, "idle"); QCOMPARE(rows[2].status, "Idle"); QCOMPARE(rows[2].tooltip, "/work/idle");
        QCOMPARE(pet::sessionRows(state, now + seq + 5000 + 3 * 60000)[2].status, "Idle · 3 min");
    }
    void hostCaptureAndTargets() {
        QProcessEnvironment env;
        env.insert("KONSOLE_DBUS_SERVICE", "org.kde.konsole-42"); env.insert("KONSOLE_DBUS_WINDOW", "/Windows/1");
        env.insert("KONSOLE_DBUS_SESSION", "/Sessions/5"); env.insert("WINDOWID", "6291463");
        auto host = capture(env, {300, 200, 100}, {"bash", "konsole", "plasmashell"});
        QCOMPARE(host["host"].toString(), "konsole"); QCOMPARE(host["host_pids"].toString(), "300,200,100");
        QCOMPARE(host["host_window"].toString(), x11Wire("6291463"));
        pet::hosts::konsole::Target konsole;
        QVERIFY(pet::hosts::konsole::decode(host["host_target"].toString(), konsole));
        QCOMPARE(konsole.service, "org.kde.konsole-42"); QCOMPARE(konsole.window, "/Windows/1"); QCOMPARE(konsole.session, 5);
        QVERIFY(!pet::hosts::konsole::decode("org.kde.konsole-42|/Windows/1|/Sessions/5;x", konsole));
        env.insert("TMUX", "/tmp/tmux-1000/default,1234,0"); env.insert("TMUX_PANE", "%7");
        host = capture(env, {300, 200}, {"bash", "tmux: server"});
        QCOMPARE(host["host"].toString(), "tmux"); // The innermost multiplexer wins.
        auto commands = selection("tmux", host["host_target"].toString());
        QCOMPARE(commands.size(), 2);
        QCOMPARE(commands[1].arguments, (QStringList{"-S", "/tmp/tmux-1000/default", "select-pane", "-t", "%7"}));
        QVERIFY(selection("tmux", "/tmp/s|%7; rm").isEmpty());
        env.insert("HERDR_PANE_ID", "p_3"); env.insert("HERDR_TAB_ID", "t_2"); env.insert("HERDR_SOCKET_PATH", "/run/user/1/herdr.sock");
        host = capture(env, {}, {});
        QCOMPARE(host["host"].toString(), "herdr"); // Unreadable ancestry keeps what the environment says.
        QVERIFY(!host.contains("host_pids"));
        commands = selection("herdr", host["host_target"].toString());
        QCOMPARE(commands.size(), 2);
        QCOMPARE(commands[0].arguments, (QStringList{"tab", "focus", "t_2"}));
        QCOMPARE(commands[1].arguments, (QStringList{"agent", "focus", "p_3"}));
        QCOMPARE(commands[1].environment.value("HERDR_SOCKET_PATH"), "/run/user/1/herdr.sock");
        QProcessEnvironment code; code.insert("TERM_PROGRAM", "vscode");
        QCOMPARE(capture(code, {9}, {"code"})["host"].toString(), "vscode");
        // VS Code started from a herdr pane in Konsole hands that pane's variables to its own terminals.
        for (const auto *name : {"HERDR_PANE_ID", "HERDR_TAB_ID", "TMUX", "TMUX_PANE", "KONSOLE_DBUS_SERVICE",
                                 "KONSOLE_DBUS_WINDOW", "KONSOLE_DBUS_SESSION", "WINDOWID"})
            code.insert(name, env.value(name));
        host = capture(code, {40, 30, 20}, {"claude", "nu", "code"});
        QCOMPARE(host["host"].toString(), "vscode");
        QVERIFY(!host.contains("host_target")); QVERIFY(!host.contains("host_window"));
        QCOMPARE(capture(code, {50, 40}, {"bash", "herdr"})["host"].toString(), "herdr"); // herdr inside VS Code.
        // Dolphin started from a herdr pane: its terminal panel inherits the pane, but Dolphin runs nearer.
        QProcessEnvironment panel;
        panel.insert("HERDR_PANE_ID", "w1:p1"); panel.insert("HERDR_TAB_ID", "w1:t1"); panel.insert("HERDR_SOCKET_PATH", "/run/h.sock");
        panel.insert("KONSOLE_DBUS_SERVICE", ":1.146"); panel.insert("KONSOLE_DBUS_SESSION", "/Sessions/1");
        host = capture(panel, {61, 60, 50, 40, 30}, {"codex", "bash", "dolphin", "bash", "herdr"});
        QCOMPARE(host["host"].toString(), "konsole"); QCOMPARE(host["host_pids"].toString(), "61,60,50,40,30");
        // The embedded panel has no Konsole window to select a tab in: Dolphin's window is raised instead.
        QVERIFY(!pet::hosts::konsole::decode(host["host_target"].toString(), konsole));
        // herdr run inside Dolphin's panel is the nearer host.
        QCOMPARE(capture(panel, {61, 60, 50, 40}, {"codex", "herdr", "bash", "dolphin"})["host"].toString(), "herdr");
        // Without a program among the ancestors, inherited Konsole variables are not Konsole's.
        QCOMPARE(capture(panel, {61, 60}, {"codex", "bash"})["host"].toString(), "terminal");
        QVERIFY(capture({}, {}, {}).isEmpty());
#ifdef PET_TEST_NATIVE
        const auto processes = pet::platform::createProcessServices();
        QCOMPARE(processes->names({QCoreApplication::applicationPid()}).value(0),
                 QFileInfo(QCoreApplication::applicationFilePath()).fileName().left(15));
        const auto ancestors = processes->ancestors(QCoreApplication::applicationPid());
        QVERIFY(ancestors.size() > 1 && ancestors.first() == QCoreApplication::applicationPid());
#endif
    }
    void herdrAttachedClientIdentity() {
        QProcessEnvironment env;
        env.insert("HOME", "/home/test");
        QCOMPARE(pet::hosts::herdr::clientSocket(env, {}), "/home/test/.config/herdr/herdr.sock");
        env.insert("HERDR_SESSION", "work");
        QCOMPARE(pet::hosts::herdr::clientSocket(env, {}), "/home/test/.config/herdr/sessions/work/herdr.sock");
        env.insert("HERDR_SOCKET_PATH", "/tmp/custom.sock");
        QCOMPARE(pet::hosts::herdr::clientSocket(env, {}), "/tmp/custom.sock");
        env.insert("XDG_CONFIG_HOME", "/config");
        QCOMPARE(pet::hosts::herdr::clientSocket(env, {"--session", "other"}), "/config/herdr/sessions/other/herdr.sock");
        QCOMPARE(pet::hosts::herdr::clientSocket(env, {"session", "attach", "work.2"}), "/config/herdr/sessions/work.2/herdr.sock");
        QCOMPARE(pet::hosts::herdr::clientSocket(env, {"--session=default"}), "/config/herdr/herdr.sock");
        QVERIFY(pet::hosts::herdr::clientSocket(env, {"server"}).isEmpty());
        QVERIFY(pet::hosts::herdr::clientSocket(env, {"tab", "focus", "t_1"}).isEmpty());
        QVERIFY(pet::hosts::herdr::clientSocket(env, {"--remote", "example"}).isEmpty());
        QVERIFY(pet::hosts::herdr::clientSocket(env, {"--session", ".."}).isEmpty());
    }
    void chooseHostWindow() {
        const QVector<pet::platform::WindowInfo> windows{{"11", 500, "notes — other — Visual Studio Code"},
                                                         {"12", 500, "main.cpp — abc-web — Visual Studio Code"},
                                                         {"21", 600, "~ : bash — Konsole"}, {"22", 600, "abc-web : claude — Konsole"}};
        using pet::platform::matchWindow;
        QCOMPARE(matchWindow({}, {900, 500, 1}, "/work/abc-web", windows), "12"); // Title names the project.
        QCOMPARE(matchWindow({}, {900, 500, 1}, "/work/unknown", windows), "11");
        QCOMPARE(matchWindow("21", {900, 600}, "/work/abc-web", windows), "21"); // $WINDOWID wins.
        QCOMPARE(matchWindow("99", {900, 600}, "/work/abc-web", windows), "22");
        QCOMPARE(matchWindow({}, {900}, "/work/abc-web", windows), QString());
    }
    void hostCapturePrecedence() {
        // herdr → tmux → Konsole → VS Code → generic terminal; each layer needs its own complete identity.
        QProcessEnvironment env;
        env.insert("HERDR_PANE_ID", "p_1"); env.insert("TMUX", "/tmp/t,1,0"); env.insert("TMUX_PANE", "%1");
        env.insert("KONSOLE_DBUS_SERVICE", "org.kde.konsole-1"); env.insert("TERM_PROGRAM", "vscode");
        QCOMPARE(capture(env, {5})["host"].toString(), "herdr");
        QCOMPARE(capture(env, {5})["host_target"].toString(), "|p_1|"); // Missing tab and socket stay empty.
        env.remove("HERDR_PANE_ID"); QCOMPARE(capture(env, {5})["host"].toString(), "tmux");
        env.remove("TMUX_PANE"); QCOMPARE(capture(env, {5})["host"].toString(), "konsole");
        QCOMPARE(capture(env, {5})["host_target"].toString(), "org.kde.konsole-1||");
        env.remove("KONSOLE_DBUS_SERVICE"); QCOMPARE(capture(env, {5})["host"].toString(), "vscode");
        QVERIFY(!capture(env, {5}).contains("host_target"));
        QCOMPARE(capture(env, {})["host"].toString(), "vscode"); // No process hints needed.
        env.remove("TERM_PROGRAM"); QCOMPARE(capture(env, {5})["host"].toString(), "terminal");
        QVERIFY(capture(env, {}).isEmpty()); // A generic terminal needs ancestors.
    }
    void hostCaptureLimits() {
        QProcessEnvironment env;
        env.insert("TMUX", "/" + QString(300, 'a') + ",1,0"); env.insert("TMUX_PANE", "%1");
        QVector<qint64> ancestors;
        for (int pid = 100; pid < 120; ++pid) ancestors.append(pid);
        auto host = capture(env, ancestors);
        QCOMPARE(host["host"].toString(), "tmux"); QVERIFY(!host.contains("host_target")); // Too long: dropped, host kept.
        QCOMPARE(host["host_pids"].toString().split(',').size(), 16); QVERIFY(host["host_pids"].toString().startsWith("100,101,"));
        for (const auto *bad : {"0", "0x1a", "-5", "12a", "123456789012345678901"}) {
            env.insert("WINDOWID", bad); QVERIFY2(!capture(env, {1}).contains("host_window"), bad);
        }
        env.insert("WINDOWID", "4194311"); QCOMPARE(capture(env, {1})["host_window"].toString(), x11Wire("4194311"));
    }
    void consoleLookupRunsUnlessAWindowIsNative() {
        using namespace pet::hosts;
        using pet::platform::nativeWindowBackend; using pet::platform::x11Backend;
        QProcessEnvironment env; env.insert("TMUX", "/tmp/tmux-1/default,1,0"); env.insert("WINDOWID", "4194311");
        auto context = Registry::builtin().capture(env, {1}, {});
        QVERIFY(!context.isNull());
        // An inherited $WINDOWID is an X11 window: it only satisfies the lookup where X11 is native.
        QCOMPARE(needsNativeWindow(context), QString(nativeWindowBackend) != x11Backend);
        context.window = {};
        QVERIFY(needsNativeWindow(context));
        context.window = {nativeWindowBackend, "1"};
        QVERIFY(!needsNativeWindow(context));
        QVERIFY(!needsNativeWindow({}));
    }
    void hostTargetCodecs() {
        // Konsole: D-Bus unique or well-known service, window and session paths.
        pet::hosts::konsole::Target konsole;
        QVERIFY(pet::hosts::konsole::decode(":1.42|/Windows/2|/Sessions/9", konsole)); QCOMPARE(konsole.session, 9);
        for (const auto *bad : {"", "||", "org.kde.konsole-1|/Windows/1", "konsole|/Windows/1|/Sessions/1",
                                "org.kde.konsole-1|/Windows/x|/Sessions/1", "org.kde.konsole-1|/Windows/1|/Sessions/1234567"})
            QVERIFY2(!pet::hosts::konsole::decode(bad, konsole), bad);
        // tmux: an optional absolute socket and a pane ID.
        auto commands = selection("tmux", "|%12");
        QCOMPARE(commands.size(), 2);
        QCOMPARE(commands[0].arguments, (QStringList{"select-window", "-t", "%12"}));
        for (const auto *bad : {"", "%1", "relative/sock|%1", "/s|1", "/s|%1|x", "/s|%1234567"})
            QVERIFY2(selection("tmux", bad).isEmpty(), bad);
        // herdr: an optional tab and socket, and a pane.
        commands = selection("herdr", "|p_1|");
        QCOMPARE(commands.size(), 1); QCOMPARE(commands[0].arguments, (QStringList{"agent", "focus", "p_1"}));
        QVERIFY(commands[0].environment.isEmpty());
        for (const auto *bad : {"", "t|p", "t||/s", "t|p 1|/s", "t;x|p|/s", "t|p|relative"})
            QVERIFY2(selection("herdr", bad).isEmpty(), bad);
        // Hosts without a selection command.
        for (const auto *host : {"konsole", "vscode", "terminal", "unknown"})
            QVERIFY(selection(host, "org.kde.konsole-1|/Windows/1|/Sessions/1").isEmpty());
    }
    void hostLabelsAndValidation() {
        const QMap<QString, QString> labels{{"konsole", "Konsole"}, {"herdr", "herdr"}, {"tmux", "tmux"},
                                            {"vscode", "VS Code"}, {"terminal", "Terminal"}};
        for (auto it = labels.begin(); it != labels.end(); ++it) QCOMPARE(label(it.key()), it.value());
        QVERIFY(label("xterm").isEmpty()); QVERIFY(label({}).isEmpty());
        // The event parser accepts exactly the known hosts, case-sensitively; host fields need no host.
        pet::Event e; QString error;
        QJsonObject o{{"version", 1}, {"provider", "claude"}, {"session_id", "s"}, {"event_id", "1"}, {"kind", "prompt"},
                      {"timestamp_ms", 1700000000000.0}};
        for (const auto &host : labels.keys()) {
            o["host"] = host; QVERIFY2(pet::Event::parse(QJsonDocument(o).toJson(), e, error), qPrintable(host));
        }
        for (const auto *bad : {"Konsole", "xterm", " tmux"}) {
            o["host"] = bad; QVERIFY2(!pet::Event::parse(QJsonDocument(o).toJson(), e, error), bad);
            QCOMPARE(error, "Invalid host identification");
        }
        o.remove("host"); o["host_pids"] = "1,2"; o["host_window"] = "7"; o["host_target"] = "anything|goes";
        QVERIFY(pet::Event::parse(QJsonDocument(o).toJson(), e, error)); QCOMPARE(e.hostTarget, "anything|goes");
        o["host_pids"] = QStringList(17, "2").join(','); QVERIFY(!pet::Event::parse(QJsonDocument(o).toJson(), e, error));
        o["host_pids"] = "1,2"; o["host_target"] = QString(257, 'a'); QVERIFY(!pet::Event::parse(QJsonDocument(o).toJson(), e, error));
    }
    void hostMetadataRefresh() {
        pet::Sessions state;
        auto hosted = [&](QString kind, QString host, QString pids, QString window, QString target) {
            auto e = event("claude", "s", kind, "/work/s");
            e.host = host; e.hostPids = pids; e.hostWindow = window; e.hostTarget = target; return e;
        };
        const auto key = QString("claude") + QChar(0x1f) + "s";
        QVERIFY(apply(state, hosted("prompt", "konsole", "10,9", "77", "org.kde.konsole-1|/Windows/1|/Sessions/1")));
        // An event without a host keeps the last known one.
        QVERIFY(apply(state, hosted("tool_start", {}, "1", "2", "x")));
        auto s = state.records().value(key);
        QCOMPARE(s.host.adapter, "konsole"); QCOMPARE(s.host.pids, (QVector<qint64>{10, 9}));
        QCOMPARE(s.host.window.backend, QString(pet::platform::nativeWindowBackend)); QCOMPARE(s.host.window.id, "77");
        // A new host replaces every field, also clearing ones it lacks.
        QVERIFY(apply(state, hosted("tool_end", "tmux", "20", {}, "/s|%3")));
        s = state.records().value(key);
        QCOMPARE(s.host.adapter, "tmux"); QCOMPARE(s.host.pids, QVector<qint64>{20}); QVERIFY(s.host.window.isNull());
        QCOMPARE(s.host.target, "/s|%3");
        QVERIFY(apply(state, hosted("session_start", "terminal", "30", {}, {})));
        s = state.records().value(key);
        QCOMPARE(s.host.adapter, "terminal"); QVERIFY(s.host.target.isEmpty());
    }
    void hostContextConversion() {
        auto context = pet::hosts::fromV1("konsole", "12,7", "8388617", "org.kde.konsole-12|/Windows/1|/Sessions/3");
        // host_window is the native desktop's window: X11, or an HWND on Windows.
        const QString native = pet::platform::nativeWindowBackend;
        QCOMPARE(context.pids, (QVector<qint64>{12, 7})); QCOMPARE(context.window.backend, native);
        const auto v1 = pet::hosts::toV1(context);
        QCOMPARE(v1["host"].toString(), "konsole"); QCOMPARE(v1["host_pids"].toString(), "12,7");
        QCOMPARE(v1["host_window"].toString(), "8388617"); QCOMPARE(v1["host_target"].toString(), context.target);
        // v1 has no field for another backend's window: it is left out, never reinterpreted.
        context.window = {"kwin", "{6f1c}"}; QVERIFY(!pet::hosts::toV1(context).contains("host_window"));
        context.window = {native == "x11" ? "windows" : "x11", "8388617"}; QVERIFY(!pet::hosts::toV1(context).contains("host_window"));
        QVERIFY(pet::hosts::toV1({}).isEmpty());
        QVERIFY(pet::hosts::fromV1("terminal", {}, {}, {}).window.isNull());
        // Targets are decoded by their adapter; hosts without one need none.
        const auto &hosts = pet::hosts::Registry::builtin();
        QCOMPARE(hosts.ids(), (QStringList{"herdr", "tmux", "konsole", "vscode", "terminal"})); // Detection order.
        QVERIFY(hosts.validTarget({"tmux", {}, {}, "/s|%1"})); QVERIFY(!hosts.validTarget({"tmux", {}, {}, "/s|1"}));
        QVERIFY(!hosts.validTarget({"konsole", {}, {}, {}})); QVERIFY(hosts.validTarget({"vscode", {}, {}, {}}));
        QVERIFY(!hosts.validTarget({"xterm", {}, {}, {}}));
    }
    void testAdapterRegistration() {
        // A host registers its capture, codec and label; sessions, alerts and the parser need no change.
        pet::hosts::Registry registry;
        registry.add({"test-term", "Test Term",
                      [](const QProcessEnvironment &env, const QVector<qint64> &, QString &target) {
                          target = env.value("TEST_TERM_TAB"); return !target.isEmpty();
                      },
                      [](const QString &target) { return target.startsWith("tab-"); }});
        registry.add(pet::hosts::terminal::capture());
        QProcessEnvironment env; env.insert("TEST_TERM_TAB", "tab-3");
        const auto context = registry.capture(env, {40});
        QCOMPARE(context.adapter, "test-term"); QCOMPARE(context.target, "tab-3"); QVERIFY(registry.validTarget(context));
        QCOMPARE(registry.capture({}, {40}).adapter, "terminal");
        pet::Event e; QString error;
        auto o = pet::hosts::toV1(context);
        for (const auto &[k, v] : std::initializer_list<std::pair<const char *, QJsonValue>>{
                 {"version", 1}, {"provider", "claude"}, {"session_id", "s"}, {"event_id", "1"}, {"kind", "prompt"},
                 {"timestamp_ms", double(now + 1)}, {"project_path", "/work/s"}})
            o[k] = v;
        QVERIFY(!pet::Event::parse(QJsonDocument(o).toJson(), e, error)); // Unknown to the built-in hosts.
        QVERIFY2(pet::Event::parse(QJsonDocument(o).toJson(), e, error, registry), qPrintable(error));
        pet::Sessions state;
        QVERIFY(state.apply(e, now + 1));
        const auto rows = pet::sessionRows(state, now + 1, registry);
        QCOMPARE(rows.size(), 1); QVERIFY(rows[0].detail.endsWith(" · Test Term"));
        QCOMPARE(state.records().first().host.target, "tab-3");
    }
    void restartAndBounds() {
        pet::Sessions state;
        for (int i = 0; i < 100; ++i) QVERIFY(apply(state, event("claude", QString("s%1").arg(i), "turn_finished")));
        QCOMPARE(state.pending().size(), pet::Sessions::maxAlerts);
        pet::AlertQueue queue; queue.sync(state.pending()); QCOMPARE(queue.more(), pet::Sessions::maxAlerts - 1);
        pet::Sessions restarted; pet::AlertQueue fresh; fresh.sync(restarted.pending());
        QVERIFY(fresh.empty()); QVERIFY(!fresh.current()); QCOMPARE(restarted.unresolvedAttention(), 0);
    }
};
QTEST_MAIN(AlertTests)
#include "alert_tests.moc"
