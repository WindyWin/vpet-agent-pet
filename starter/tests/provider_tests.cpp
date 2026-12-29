#include "providers/adapters.h"
#include "providers/integrations.h"
#include "providers/registry.h"
#include "sessions/alerts.h"
#include "sessions/state.h"
#include "ipc/local.h"
#include <QTest>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QDir>
#include <QTemporaryDir>
#include <QProcess>
#include <QSet>
#include <QDateTime>

class ProviderTests : public QObject {
    Q_OBJECT
    const qint64 now = 1791072000000;
    QJsonObject payload(QString name, QString tool = {}) {
        QJsonObject in{{"session_id", "parent"}, {"cwd", "/projects/example"}, {"hook_event_name", name}};
        if (!tool.isEmpty()) { in["tool_use_id"] = tool; in["tool_name"] = "Read"; }
        return in;
    }
    pet::Event event(QString provider, QJsonObject input, qint64 stamp) {
        pet::Event e; QString error;
        if (!pet::Event::parse(QJsonDocument(pet::normalizeHook(provider, input, stamp)).toJson(), e, error)) QTest::qFail(qPrintable(error), __FILE__, __LINE__);
        return e;
    }
private slots:
    void additionalProviderEvents() {
        QCOMPARE(pet::providers().size(), 4);
        QVERIFY(!pet::findProvider("unknown"));
        auto open = QJsonObject{{"type", "tool.execute.before"}, {"sessionID", "s"}, {"callID", "a"},
                               {"tool", "read"}, {"directory", "/repo"}, {"output", "PRIVATE"}};
        auto first = pet::normalizeHook("opencode", open, now);
        QCOMPARE(first["activity"].toString(), QString("reading"));
        QCOMPARE(first["event_id"], pet::normalizeHook("opencode", open, now + 1)["event_id"]);
        // OpenCode and Antigravity name their tools differently from Claude; each maps to the same activity classes.
        const QList<QPair<QString, QString>> openCodeTools{{"bash", "executing"}, {"edit", "editing"}, {"write", "editing"}, {"patch", "editing"},
            {"glob", "searching"}, {"grep", "searching"}, {"list", "searching"}, {"webfetch", "browsing"}, {"websearch", "browsing"},
            {"task", "delegating"}, {"todowrite", "working"}, {"mcp_server_tool", "working"}};
        for (const auto &[tool, activity] : openCodeTools) {
            open["tool"] = tool;
            QCOMPARE(pet::normalizeHook("opencode", open, now)["activity"].toString(), activity);
        }
        open["tool"] = "read";
        const QList<QPair<QString, QString>> antigravityTools{{"run_command", "executing"}, {"view_file", "reading"}, {"grep_search", "searching"},
            {"find_by_name", "searching"}, {"read_url_content", "browsing"}, {"search_web", "browsing"},
            {"invoke_subagent", "delegating"}, {"start_subagent", "delegating"}, {"manage_subagents", "delegating"},
            {"search_directory", "searching"}, {"find_file", "searching"}, {"list_directory", "searching"},
            {"edit_file", "editing"}, {"create_file", "editing"}, {"replace_file_content", "editing"}, {"write_to_file", "editing"},
            // Antigravity CLI (agy) built-in names, reviewed 2026-12-29.
            {"write_file", "editing"}, {"read_file", "reading"}, {"manage_task", "executing"}, {"define_subagent", "delegating"},
            {"send_message", "delegating"}, {"read_resource", "reading"}, {"list_resources", "searching"},
            {"browser_navigate", "browsing"}, {"browser_click", "browsing"}, {"call_mcp_tool", "working"}, {"mcp_github_search", "working"},
            {"generate_image", "working"}, {"schedule", "working"}};
        for (const auto &[tool, activity] : antigravityTools) {
            const QJsonObject step{{"hook_event_name", "PreToolUse"}, {"conversationId", "c"}, {"stepIdx", 1}, {"toolCall", QJsonObject{{"name", tool}}}};
            QCOMPARE(pet::normalizeHook("antigravity", step, now)["activity"].toString(), activity);
        }
        QVERIFY(!QJsonDocument(first).toJson().contains("PRIVATE"));
        pet::Sessions sessions;
        QVERIFY(sessions.apply(event("opencode", open, now), now));
        open["callID"] = "b"; open["tool"] = "bash";
        QVERIFY(sessions.apply(event("opencode", open, now + 1), now + 1));
        open["type"] = "tool.error";
        QVERIFY(sessions.apply(event("opencode", open, now + 2), now + 2));
        QCOMPARE(sessions.records().first().tools.size(), 1);
        QVERIFY(sessions.records().first().tools.contains("a"));
        open["type"] = "permission.asked";
        QCOMPARE(pet::normalizeHook("opencode", open, now)["reason"].toString(), QString("approval"));
        open["type"] = "question.asked";
        QCOMPARE(pet::normalizeHook("opencode", open, now)["reason"].toString(), QString("input"));
        open["type"] = "session.error"; open["aborted"] = true;
        QCOMPARE(pet::normalizeHook("opencode", open, now)["kind"].toString(), QString("interrupt"));
        // A quota stop is a failed turn with the plugin's reason; an interruption or other reason carries none.
        open["reason"] = "limit";
        QVERIFY(!pet::normalizeHook("opencode", open, now).contains("reason"));
        open["aborted"] = false;
        QCOMPARE(pet::normalizeHook("opencode", open, now)["kind"].toString(), QString("turn_failed"));
        QCOMPARE(pet::normalizeHook("opencode", open, now)["reason"].toString(), QString("limit"));
        open["reason"] = "billing";
        QCOMPARE(pet::normalizeHook("opencode", open, now)["reason"].toString(), QString("billing"));
        QVERIFY(sessions.apply(event("opencode", open, now + 3), now + 3));
        QCOMPARE(sessions.records().first().state, QString("exhausted"));
        QCOMPARE(sessions.heardProjects("opencode"), QStringList{"/repo"}); // Settings looks there for a workspace install.
        QVERIFY(sessions.heardProjects("claude").isEmpty());
        QCOMPARE(sessions.records().first().reason, QString("billing"));
        open["reason"] = "provider.auth";
        QVERIFY(!pet::normalizeHook("opencode", open, now).contains("reason"));
        open.remove("reason");
        QVERIFY(!pet::normalizeHook("opencode", open, now).contains("reason"));
        open["type"] = "session.idle"; open["parentID"] = "parent";
        QCOMPARE(pet::normalizeHook("opencode", open, now)["kind"].toString(), QString("session_end"));
        open["type"] = "tool.execute.before"; open.remove("callID");
        QVERIFY(pet::normalizeHook("opencode", open, now).isEmpty());

        QJsonObject ag{{"hook_event_name", "PreToolUse"}, {"conversationId", "s"}, {"stepIdx", 0},
            {"workspacePaths", QJsonArray{"/repo"}}, {"transcriptPath", "PRIVATE"},
            {"toolCall", QJsonObject{{"name", "run_command"}, {"args", QJsonObject{{"CommandLine", "rm -rf PRIVATE"}}}}}};
        first = pet::normalizeHook("antigravity", ag, now);
        QCOMPARE(first["tool_id"].toString(), QString("0")); QVERIFY(first["risky"].toBool());
        QVERIFY(!QJsonDocument(first).toJson().contains("PRIVATE"));
        ag["hook_event_name"] = "PostToolUse"; ag["error"] = "PRIVATE failure";
        auto last = pet::normalizeHook("antigravity", ag, now);
        QCOMPARE(last["kind"].toString(), QString("error")); QCOMPARE(first["tool_id"], last["tool_id"]);
        QVERIFY(first["event_id"] != last["event_id"]);
        for (const auto &step : {QJsonValue(-1), QJsonValue(1.5), QJsonValue("1"), QJsonValue()}) {
            ag["stepIdx"] = step; QVERIFY(pet::normalizeHook("antigravity", ag, now).isEmpty());
        }
        ag["hook_event_name"] = "Stop"; ag.remove("error"); ag["fullyIdle"] = false;
        QVERIFY(pet::normalizeHook("antigravity", ag, now)["waiting"].toBool());
        ag["terminationReason"] = "error";
        QCOMPARE(pet::normalizeHook("antigravity", ag, now)["kind"].toString(), QString("turn_failed"));
        ag["hook_event_name"] = "Unknown";
        QVERIFY(pet::normalizeHook("antigravity", ag, now).isEmpty());
        ag["hook_event_name"] = "PreInvocation"; ag["invocationNum"] = 0;
        QCOMPARE(pet::normalizeHook("antigravity", ag, now)["kind"].toString(), QString("prompt"));
        ag["invocationNum"] = 1;
        QVERIFY(pet::normalizeHook("antigravity", ag, now).isEmpty());
        // Proto JSON may omit a zero invocationNum, or send an int64 as a string.
        ag.remove("invocationNum");
        QCOMPARE(pet::normalizeHook("antigravity", ag, now)["kind"].toString(), QString("prompt"));
        ag["invocationNum"] = "0";
        QCOMPARE(pet::normalizeHook("antigravity", ag, now)["kind"].toString(), QString("prompt"));
        ag["invocationNum"] = "2";
        QVERIFY(pet::normalizeHook("antigravity", ag, now).isEmpty());
        // terminationReason is an upper-case enum; a cancel is an interruption, not a failure.
        QJsonObject stop{{"hook_event_name", "Stop"}, {"conversationId", "s"}, {"fullyIdle", true}};
        QCOMPARE(pet::normalizeHook("antigravity", stop, now)["kind"].toString(), QString("turn_finished"));
        stop["terminationReason"] = "ERROR";
        QCOMPARE(pet::normalizeHook("antigravity", stop, now)["kind"].toString(), QString("turn_failed"));
        stop["terminationReason"] = "USER_CANCELED";
        QCOMPARE(pet::normalizeHook("antigravity", stop, now)["kind"].toString(), QString("interrupt"));
        stop["terminationReason"] = "NO_TOOL_CALL";
        QCOMPARE(pet::normalizeHook("antigravity", stop, now)["kind"].toString(), QString("turn_finished"));
        stop["terminationReason"] = "MAX_INVOCATIONS";
        QCOMPARE(pet::normalizeHook("antigravity", stop, now)["kind"].toString(), QString("turn_finished"));
        QVERIFY(!pet::normalizeHook("antigravity", stop, now).contains("reason"));
        // The turn's token budget running out, or a quota error, is a usage limit; the error text never leaves.
        stop["terminationReason"] = "MAX_TOKEN_BUDGET_EXCEEDED";
        auto budget = pet::normalizeHook("antigravity", stop, now);
        QCOMPARE(budget["kind"].toString(), QString("turn_failed")); QCOMPARE(budget["reason"].toString(), QString("limit"));
        stop["terminationReason"] = "ERROR";
        const QList<QPair<QString, QString>> quotaErrors{
            {"HTTP 429 RESOURCE_EXHAUSTED PRIVATE", "limit"}, {"Resource exhausted (code 429)", "limit"},
            {"Quota exceeded for model PRIVATE", "limit"}, {"rate limit reached", "limit"}, {"Too Many Requests", "limit"},
            {"429 despite 35,000 available AI credits", "limit"}, {"Insufficient AI credits", "billing"},
            {"billing account disabled", "billing"}, {"Agent execution terminated due to error", ""}, {"exit code 4290", ""}};
        for (const auto &[text, reason] : quotaErrors) {
            stop["error"] = text;
            const auto failed = pet::normalizeHook("antigravity", stop, now);
            QCOMPARE(failed["kind"].toString(), QString("turn_failed"));
            QCOMPARE(failed["reason"].toString(), reason);
            QVERIFY(!QJsonDocument(failed).toJson().contains("PRIVATE"));
            QVERIFY(!QJsonDocument(failed).toJson().contains("error\""));
        }
        stop.remove("error");
        {
            pet::Sessions quota;
            stop["terminationReason"] = "MAX_TOKEN_BUDGET_EXCEEDED";
            QVERIFY(quota.apply(event("antigravity", stop, now), now));
            QCOMPARE(quota.records().first().state, QString("exhausted"));
            QCOMPARE(quota.records().first().reason, QString("limit"));
        }
        // With no workspace the agent's working directory labels the session.
        {
            QJsonObject bare{{"hook_event_name", "SessionStart"}, {"conversationId", "s"}, {"workspacePaths", QJsonArray{}}, {"cwd", "/home/u/proj"}};
            QCOMPARE(pet::normalizeHook("antigravity", bare, now)["project_path"].toString(), QString("/home/u/proj"));
            bare["workspacePaths"] = QJsonArray{"/repo"};
            QCOMPARE(pet::normalizeHook("antigravity", bare, now)["project_path"].toString(), QString("/repo"));
            bare["workspacePaths"] = QJsonArray{}; bare["cwd"] = "";
            QVERIFY(!pet::normalizeHook("antigravity", bare, now).contains("project_path"));
        }
        stop["terminationReason"] = "NO_TOOL_CALL";
        // hookEventName from the payload is used when no --event name was registered.
        QJsonObject named{{"hookEventName", "SessionStart"}, {"conversationId", "s"}};
        QCOMPARE(pet::normalizeHook("antigravity", named, now)["kind"].toString(), QString("session_start"));
        // A subagent's conversation names the top-level one; its finish ends only its own session.
        stop["terminationReason"] = "NO_TOOL_CALL"; stop["conversationId"] = "child"; stop["rootConversationId"] = "s";
        auto child = pet::normalizeHook("antigravity", stop, now);
        QCOMPARE(child["parent_id"].toString(), QString("s"));
        QCOMPARE(child["kind"].toString(), QString("session_end"));
        stop["rootConversationId"] = "child";
        QVERIFY(!pet::normalizeHook("antigravity", stop, now).contains("parent_id"));
        // ask_question waits for your answer until its PostToolUse; the question text never leaves.
        QJsonObject ask{{"hook_event_name", "PreToolUse"}, {"conversationId", "s"}, {"stepIdx", 4},
            {"toolCall", QJsonObject{{"name", "ask_question"}, {"args", QJsonObject{{"Question", "PRIVATE"}}}}}};
        const auto asked = pet::normalizeHook("antigravity", ask, now);
        QCOMPARE(asked["kind"].toString(), QString("attention")); QCOMPARE(asked["reason"].toString(), QString("input"));
        QCOMPARE(asked["tool_id"].toString(), QString("4")); QVERIFY(!QJsonDocument(asked).toJson().contains("PRIVATE"));
        pet::Sessions agSessions;
        QVERIFY(agSessions.apply(event("antigravity", ask, now), now));
        QCOMPARE(agSessions.records().first().state, QString("attention"));
        ask["hook_event_name"] = "PostToolUse";
        QVERIFY(agSessions.apply(event("antigravity", ask, now + 1), now + 1));
        QVERIFY(agSessions.records().first().state != QString("attention"));
    }
    void codexSubagentCallbacks() {
        // Codex sends the session tree's ID as session_id; Stop, Interrupt and SessionStart carry no agent_id, so the
        // thread's own rollout file tells a subagent's callback from its parent's. The path never leaves the hook.
        const QString root = "01a255d7-0b17-7c30-bbf1-9a9d6231c4ad", child = "01a25a0b-bc0c-7c12-9e96-b4bd4bd0c42a";
        auto codex = [&](const QString &name, const QString &thread) {
            auto in = payload(name); in["session_id"] = root;
            in["transcript_path"] = "/home/u/.codex/sessions/2026/12/09/rollout-2026-12-09T16-04-08-" + thread + ".jsonl";
            return in;
        };
        auto out = pet::normalizeHook("codex", codex("Stop", child), now);
        QCOMPARE(out["session_id"].toString(), child); QCOMPARE(out["parent_id"].toString(), root);
        QCOMPARE(out["kind"].toString(), QString("session_end")); // A child's stop never finishes its parent's turn.
        QVERIFY(!QJsonDocument(out).toJson().contains("rollout"));
        out = pet::normalizeHook("codex", codex("Interrupt", child), now);
        QCOMPARE(out["session_id"].toString(), child); QCOMPARE(out["kind"].toString(), QString("interrupt"));
        out = pet::normalizeHook("codex", codex("Stop", root), now);
        QCOMPARE(out["session_id"].toString(), root); QVERIFY(!out.contains("parent_id"));
        QCOMPARE(out["kind"].toString(), QString("turn_finished"));
        // An unrecognised path changes nothing; Claude's transcripts are not read this way.
        auto odd = codex("Stop", child); odd["transcript_path"] = "/tmp/notes.jsonl";
        QVERIFY(!pet::normalizeHook("codex", odd, now).contains("parent_id"));
        QVERIFY(!pet::normalizeHook("claude", codex("Stop", child), now).contains("parent_id"));
        // agent_id still names the child where Codex sends it; one equal to the session is no child at all.
        auto request = codex("PermissionRequest", child); request["agent_id"] = child;
        out = pet::normalizeHook("codex", request, now);
        QCOMPARE(out["session_id"].toString(), child); QCOMPARE(out["parent_id"].toString(), root);
        request["agent_id"] = root; request["transcript_path"] = QJsonValue();
        out = pet::normalizeHook("codex", request, now);
        QCOMPARE(out["session_id"].toString(), root); QVERIFY(!out.contains("parent_id"));
        auto self = payload("SubagentStart"); self["agent_id"] = "parent";
        QVERIFY(pet::normalizeHook("claude", self, now).isEmpty());
        // Through Sessions: the child's request and stop leave the parent working.
        pet::Sessions sessions; qint64 stamp = now;
        auto apply = [&](QJsonObject in) { const auto e = event("codex", in, ++stamp); return sessions.apply(e, stamp); };
        auto prompt = codex("UserPromptSubmit", root);
        QVERIFY(apply(prompt));
        request = codex("PermissionRequest", child); request["agent_id"] = child;
        QVERIFY(apply(request)); QCOMPARE(sessions.records().size(), 2);
        QCOMPARE(sessions.aggregate(stamp), QString("attention"));
        QVERIFY(apply(codex("Stop", child))); QCOMPARE(sessions.records().size(), 1);
        QCOMPARE(sessions.aggregate(stamp), QString("thinking"));
    }
    void selfParentIgnored() {
        // A session named as its own parent (a normalized event from another source) stays top-level.
        pet::Sessions sessions;
        pet::Event e; QString error;
        QVERIFY(pet::Event::parse(R"({"version":1,"provider":"codex","session_id":"a","event_id":"1","kind":"prompt","timestamp_ms":1791072000000,"parent_id":"a"})", e, error));
        QVERIFY(sessions.apply(e, now));
        QVERIFY(sessions.records().first().parent.isEmpty());
        QCOMPARE(pet::sessionRows(sessions, now).size(), 1);
    }
    void backgroundWaitingStops() {
        auto input = payload("Stop");
        input["background_tasks"] = QJsonArray{QJsonObject{{"id", "PRIVATE"}, {"type", "shell"},
            {"command", "PRIVATE command"}, {"description", "PRIVATE description"}}};
        auto out = pet::normalizeHook("claude", input, now);
        QCOMPARE(out["kind"].toString(), QString("turn_finished"));
        QVERIFY(out["waiting"].toBool());
        QVERIFY(!QJsonDocument(out).toJson().contains("PRIVATE"));
        QVERIFY(!out.contains("background_tasks"));
        QVERIFY(!pet::normalizeHook("codex", input, now).contains("waiting"));
        input["agent_id"] = "child";
        out = pet::normalizeHook("claude", input, now);
        QCOMPARE(out["kind"].toString(), QString("session_end")); QVERIFY(!out.contains("waiting"));
        input.remove("agent_id");
        for (const auto &value : {QJsonValue(QJsonArray{}), QJsonValue("bad"), QJsonValue(QJsonObject{}), QJsonValue()}) {
            input["background_tasks"] = value;
            out = pet::normalizeHook("claude", input, now);
            QCOMPARE(out["kind"].toString(), QString("turn_finished")); QVERIFY(!out.contains("waiting"));
        }
        input.remove("background_tasks");
        QVERIFY(!pet::normalizeHook("claude", input, now).contains("waiting"));
        // Through Sessions: the parent waits, a child's Stop ends only the child, and any other
        // background_tasks value finishes the turn.
        const QJsonArray tasks{QJsonObject{{"id", "PRIVATE"}, {"type", "shell"}}};
        pet::Sessions sessions; qint64 stamp = now;
        auto apply = [&](QJsonObject in) { const auto e = event("claude", in, ++stamp); return sessions.apply(e, stamp); };
        QVERIFY(apply(payload("UserPromptSubmit")));
        auto child = payload("SubagentStart"); child["agent_id"] = "child";
        QVERIFY(apply(child)); QCOMPARE(sessions.records().size(), 2);
        child["hook_event_name"] = "Stop"; child["background_tasks"] = tasks;
        QVERIFY(apply(child)); QCOMPARE(sessions.records().size(), 1);
        QCOMPARE(sessions.records().first().id, QString("parent")); QCOMPARE(sessions.aggregate(stamp), QString("thinking"));
        auto stop = payload("Stop"); stop["background_tasks"] = tasks;
        QVERIFY(apply(stop)); QCOMPARE(sessions.aggregate(stamp), QString("waiting"));
        QVERIFY(sessions.pending().isEmpty());
        for (const auto &value : {QJsonValue(QJsonArray{}), QJsonValue("bad"), QJsonValue(QJsonObject{}), QJsonValue(),
                                  QJsonValue(QJsonValue::Undefined)}) { // Undefined: the field is missing.
            pet::Sessions plain; stamp = now;
            QVERIFY(plain.apply(event("claude", payload("UserPromptSubmit"), ++stamp), stamp));
            stop = payload("Stop"); stop.insert("background_tasks", value);
            QVERIFY(plain.apply(event("claude", stop, ++stamp), stamp));
            QCOMPARE(plain.aggregate(stamp), QString("turn-finished"));
            QCOMPARE(plain.pending().size(), 1);
        }
    }
    void fixtures() {
        QFile file(PROVIDER_FIXTURE_PATH); QVERIFY(file.open(QIODevice::ReadOnly));
        const auto rows = QJsonDocument::fromJson(file.readAll()).array(); QVERIFY(rows.size() > 20);
        for (const auto &value : rows) {
            const auto row = value.toObject();
            const auto result = pet::normalizeHook(row["provider"].toString(), row["input"].toObject(), now);
            QCOMPARE(result["kind"].toString(), row["kind"].toString());
            QCOMPARE(result["reason"].toString(), row["reason"].toString());
            if (!result.isEmpty()) {
                pet::Event e; QString error;
                QVERIFY2(pet::Event::parse(QJsonDocument(result).toJson(), e, error), qPrintable(error));
                const auto bytes = QJsonDocument(result).toJson();
                QVERIFY(!bytes.contains("PRIVATE")); QVERIFY(!bytes.contains("tool_response"));
            }
        }
    }
    void identityAndValidation() {
        const auto input = payload("PreToolUse", "call");
        auto first = pet::normalizeHook("claude", input, now);
        auto retry = pet::normalizeHook("claude", input, now + 20);
        QCOMPARE(first["event_id"], retry["event_id"]);
        QVERIFY(first["event_id"] != pet::normalizeHook("claude", payload("PostToolUse", "call"), now)["event_id"]);
        QVERIFY(pet::normalizeHook("claude", payload("PreToolUse"), now).isEmpty());
        auto bad = input; bad["session_id"] = 12; QVERIFY(pet::normalizeHook("claude", bad, now).isEmpty());
        bad = input; bad["session_id"] = "bad\nidentity"; QVERIFY(pet::normalizeHook("claude", bad, now).isEmpty());
        QVERIFY(pet::normalizeHook("unknown", input, now).isEmpty());
        auto large = payload("UserPromptSubmit"); large["prompt"] = QString(20000, 'x');
        QVERIFY(!pet::normalizeHook("codex", large, now).isEmpty());
    }
    void destructiveCommands() {
        for (const auto *command : {"rm -rf build", "rm -fr /tmp/x", "rm -r -f x", "rm --recursive --force x", "sudo rm -Rf /",
                                    "cd repo && rm -rf node_modules", "find . -name '*.o' | xargs rm -rf", "echo ok; /bin/rm -rf ~",
                                    "git push --force", "git push -f origin main", "git push origin +main",
                                    "git -C repo push --force-with-lease", "git reset --hard HEAD~3", "git clean -fdx",
                                    "mkfs.ext4 /dev/sdb1", "dd if=image.iso of=/dev/sda bs=4M", "psql -c 'DROP TABLE users'",
                                    "sqlite3 app.db \"truncate table logs\"", "LANG=C rm -rf out", "bash -lc 'rm -rf out'"})
            QVERIFY2(pet::destructiveCommand(command), command);
        for (const auto *command : {"", "rm file.txt", "rm -r build", "rm -f file", "ls -rf", "grep -rf patterns.txt .",
                                    "git push", "git push -u origin feature-fix", "git push --follow-tags",
                                    "git reset --soft HEAD~1", "git clean -n", "git commit -m 'force push later'",
                                    "dd if=/dev/zero of=disk.img", "echo 'select * from dropbox'", "cmake --build build",
                                    "bash -lc 'make test'", "sh scripts/build.sh"})
            QVERIFY2(!pet::destructiveCommand(command), command);
        // The shared splitter: timeout and keywords are skipped, quoted text is one argument, and
        // unbalanced quotes (an apostrophe in a here-document) fall back to dropping them.
        for (const auto *command : {"timeout 60 rm -rf x", "if true; then rm -rf x; fi", "sh -c 'cd x && rm -rf y'",
                                    "echo \"$(rm -rf x)\"", "cat > f <<EOF\nit's\nEOF\nrm -rf build"})
            QVERIFY2(pet::destructiveCommand(command), command);
        QVERIFY(!pet::destructiveCommand("git commit -m 'fix; rm -rf build'"));
        // The hook flags a tool start; the command itself never leaves it.
        for (const auto &provider : {QString("claude"), QString("codex")}) {
            auto start = payload("PreToolUse", "call"); start["tool_name"] = "Bash";
            start["tool_input"] = QJsonObject{{"command", "rm -rf build-output"}};
            auto result = pet::normalizeHook(provider, start, now);
            QCOMPARE(result["risky"], QJsonValue(true)); QVERIFY(event(provider, start, now).risky);
            const auto bytes = QJsonDocument(result).toJson();
            QVERIFY(!bytes.contains("rm -rf")); QVERIFY(!bytes.contains("build-output"));
            start["tool_input"] = QJsonObject{{"command", QJsonArray{"git", "push", "--force"}}};
            QCOMPARE(pet::normalizeHook(provider, start, now)["risky"], QJsonValue(true));
            start["tool_input"] = QJsonObject{{"command", QJsonArray{"bash", "-lc", "git reset --hard"}}};
            QCOMPARE(pet::normalizeHook(provider, start, now)["risky"], QJsonValue(true));
            start["tool_input"] = QJsonObject{{"command", "cargo test"}};
            QVERIFY(!pet::normalizeHook(provider, start, now).contains("risky"));
            auto end = payload("PostToolUse", "call"); end["tool_input"] = QJsonObject{{"command", "rm -rf build-output"}};
            QVERIFY(!pet::normalizeHook(provider, end, now).contains("risky"));
        }
        // OpenCode's plugin hands the hook a shell tool's command line (bash on OpenCode 1, shell on 2) the same way.
        for (const auto &tool : {QString("bash"), QString("shell")}) {
            QJsonObject start{{"type", "tool.execute.before"}, {"sessionID", "s"}, {"callID", "c"}, {"tool", tool},
                              {"command", "rm -rf build-output"}};
            auto result = pet::normalizeHook("opencode", start, now);
            QCOMPARE(result["risky"], QJsonValue(true)); QVERIFY(event("opencode", start, now).risky);
            QCOMPARE(result["activity"].toString(), QString("editing"));
            const auto bytes = QJsonDocument(result).toJson();
            QVERIFY(!bytes.contains("rm -rf")); QVERIFY(!bytes.contains("build-output"));
            start["command"] = "bash -lc 'git push --force origin main'";
            QCOMPARE(pet::normalizeHook("opencode", start, now)["risky"], QJsonValue(true));
            start["command"] = "cargo test";
            QVERIFY(!pet::normalizeHook("opencode", start, now).contains("risky"));
            start.remove("command");
            QVERIFY(!pet::normalizeHook("opencode", start, now).contains("risky"));
            start["command"] = "rm -rf build-output"; start["type"] = "tool.execute.after";
            QVERIFY(!pet::normalizeHook("opencode", start, now).contains("risky"));
        }
    }
    void commandActivities() {
        const QList<QPair<const char *, const char *>> rows{
            {"cd starter && grep -n tool docs/x.md | cut -c1-220 | head -30; echo ===; grep -n foo t.cpp", "searching"},
            {"rg -n 'a|b' src", "searching"}, {"find . -name '*.cpp'", "searching"}, {"/usr/bin/grep -r x .", "searching"},
            {"git ls-files | wc -l", "searching"}, {"timeout 5 grep x f", "searching"}, {"xargs -0 grep x", "searching"},
            {"cat f.txt", "reading"}, {"sed -n '1,40p' f.cpp", "reading"}, {"awk '$1 > 5' data", "reading"},
            {"git status && git diff", "reading"}, {"git -C repo log --oneline", "reading"}, {"git stash list", "reading"},
            {"git branch", "reading"}, {"jq .name pet.json 2>/dev/null", "reading"}, {"grep x f 2>&1 | head", "searching"},
            {"diff <(sort a) <(sort b)", "reading"}, {"ls >/dev/null 2>&1", "searching"},
            {"curl -s https://example.com", "browsing"}, {"gh pr view 1", "browsing"}, {"git fetch origin", "browsing"},
            {"sed -i s/a/b/ f", "editing"}, {"sed -Ei 's/a/b/' f", "editing"}, {"perl -pi -e 's/a/b/' f", "editing"},
            {"mkdir -p out && cp a out/", "editing"}, {"echo hi > notes.txt", "editing"}, {"cat a b >> all.txt", "editing"},
            {"git add -A && git commit -m 'x'", "editing"}, {"git branch -D old", "editing"}, {"git stash", "editing"},
            {"cd x && sed -i s/a/b/ f && cat f", "editing"}, {"cat > f.txt <<'EOF'\nmake all\nrm -rf x\nEOF", "editing"},
            {"claude -p hi", "delegating"},
            {"npm test | tail -5", "executing"}, {"cmake --build build", "executing"}, {"./run.sh", "executing"},
            {". env.sh && ls", "executing"}, {"git push", "executing"}, {"make > build.log", "executing"},
            {"cd x", "executing"}, {"echo hi; true", "executing"}, {"", "executing"},
            {"bash -lc \"rg x\"", "searching"}, {"bash -lc 'git diff | head'", "reading"},
            {"for f in *.cpp; do grep -c x $f; done", "searching"}, {"if [ -f x ]; then cat x; fi", "reading"}};
        for (const auto &[command, activity] : rows) QVERIFY2(pet::commandActivity(command) == activity,
            qPrintable(QString("%1 -> %2").arg(command, pet::commandActivity(command))));
        // In the hook the command decides a shell tool's class and never leaves it.
        for (const auto &provider : {QString("claude"), QString("codex")}) {
            auto start = payload("PreToolUse", "call"); start["tool_name"] = "Bash";
            start["tool_input"] = QJsonObject{{"command", "grep -rn PRIVATE ."}};
            auto out = pet::normalizeHook(provider, start, now);
            QCOMPARE(out["activity"].toString(), QString("searching"));
            QVERIFY(!QJsonDocument(out).toJson().contains("PRIVATE"));
            QCOMPARE(event(provider, start, now).activity, QString("searching"));
            start["tool_input"] = QJsonObject{{"command", QJsonArray{"bash", "-lc", "git diff PRIVATE"}}};
            out = pet::normalizeHook(provider, start, now);
            QCOMPARE(out["activity"].toString(), QString("reading")); QVERIFY(!QJsonDocument(out).toJson().contains("PRIVATE"));
            start.remove("tool_input");
            QCOMPARE(pet::normalizeHook(provider, start, now)["activity"].toString(), QString("executing"));
            // Only shell tools are reclassified.
            start["tool_name"] = "Edit"; start["tool_input"] = QJsonObject{{"command", "cat PRIVATE"}};
            QCOMPARE(pet::normalizeHook(provider, start, now)["activity"].toString(), QString("editing"));
        }
        // OpenCode: bash (1) and shell (2) are classed by their command line; another tool keeps its own class.
        for (const auto &tool : {QString("bash"), QString("shell")}) {
            QJsonObject start{{"type", "tool.execute.before"}, {"sessionID", "s"}, {"callID", "c"}, {"tool", tool},
                              {"command", "grep -rn PRIVATE ."}};
            auto out = pet::normalizeHook("opencode", start, now);
            QCOMPARE(out["activity"].toString(), QString("searching"));
            QVERIFY(!QJsonDocument(out).toJson().contains("PRIVATE"));
            QCOMPARE(event("opencode", start, now).activity, QString("searching"));
            start["command"] = "sed -i s/PRIVATE/x/ f";
            QCOMPARE(pet::normalizeHook("opencode", start, now)["activity"].toString(), QString("editing"));
            start["command"] = "npm test";
            QCOMPARE(pet::normalizeHook("opencode", start, now)["activity"].toString(), QString("executing"));
            start.remove("command");
            QCOMPARE(pet::normalizeHook("opencode", start, now)["activity"].toString(), QString("executing"));
        }
        const QJsonObject openRead{{"type", "tool.execute.before"}, {"sessionID", "s"}, {"callID", "c"}, {"tool", "read"},
                                   {"command", "grep PRIVATE f"}};
        QCOMPARE(pet::normalizeHook("opencode", openRead, now)["activity"].toString(), QString("reading"));
        const QJsonObject ag{{"hook_event_name", "PreToolUse"}, {"conversationId", "c1"}, {"stepIdx", 3},
            {"toolCall", QJsonObject{{"name", "run_command"}, {"args", QJsonObject{{"CommandLine", "cat PRIVATE"}}}}}};
        const auto out = pet::normalizeHook("antigravity", ag, now);
        QCOMPARE(out["activity"].toString(), QString("reading"));
        QVERIFY(!QJsonDocument(out).toJson().contains("PRIVATE"));
    }
    void concurrentAndChildren() {
        for (const auto &provider : {QString("claude"), QString("codex")}) {
            pet::Sessions sessions; qint64 stamp = now;
            auto apply = [&](QJsonObject in) { const auto e = event(provider, in, ++stamp); return sessions.apply(e, stamp); };
            QVERIFY(apply(payload("PreToolUse", "a"))); // missed SessionStart
            auto work = payload("PreToolUse", "b"); work["tool_name"] = "Bash";
            QVERIFY(apply(work)); QCOMPARE(sessions.aggregate(stamp), "executing");
            QVERIFY(!apply(work)); // duplicate delivery
            QVERIFY(apply(payload("PostToolUse", "a"))); QCOMPARE(sessions.aggregate(stamp), "executing");
            auto failure = payload(provider == "claude" ? "PostToolUseFailure" : "PostToolUse", "b");
            failure["tool_response"] = QJsonObject{{"isError", true}};
            QVERIFY(apply(failure)); QCOMPARE(sessions.aggregate(stamp), "error");
            sessions.expire(stamp + 4001); QCOMPARE(sessions.aggregate(stamp), "thinking");
            QVERIFY(sessions.records().first().tools.isEmpty());
            auto child = payload("SubagentStart"); child["agent_id"] = "child";
            QVERIFY(apply(child)); QCOMPARE(sessions.records().size(), 2);
            child["hook_event_name"] = "SubagentStop";
            QVERIFY(apply(child)); QCOMPARE(sessions.records().size(), 1);
            QCOMPARE(sessions.aggregate(stamp), "thinking");
            QVERIFY(sessions.pending().size() == 1); // error only, no child finish alert
            QVERIFY(apply(payload("PermissionRequest"))); QCOMPARE(sessions.aggregate(stamp), "attention");
            QVERIFY(apply(payload("UserPromptSubmit"))); QCOMPARE(sessions.aggregate(stamp), "thinking");
            QVERIFY(apply(payload("Stop"))); QCOMPARE(sessions.aggregate(stamp), "turn-finished");
            QVERIFY(apply(payload("SessionEnd"))); QVERIFY(sessions.records().isEmpty());
            pet::Sessions restarted;
            QVERIFY(restarted.apply(event(provider, payload("PostToolUse", "missed"), ++stamp), stamp));
            QCOMPARE(restarted.aggregate(stamp), "thinking");
        }
    }
    void stopFailure() {
        QVERIFY(pet::hookEvents("claude").contains("StopFailure")); QVERIFY(!pet::hookEvents("codex").contains("StopFailure"));
        auto failed = payload("StopFailure"); failed["error_type"] = "rate_limit";
        auto out = pet::normalizeHook("claude", failed, now);
        QCOMPARE(out["kind"].toString(), "turn_failed"); QCOMPARE(out["reason"].toString(), "limit");
        QVERIFY(!QJsonDocument(out).toJson().contains("rate_limit")); // The category is mapped, never sent.
        failed["error_type"] = "server_error";
        QVERIFY(!pet::normalizeHook("claude", failed, now).contains("reason"));
        // A subagent's failure ends the subagent; it never marks the parent's turn.
        failed["error_type"] = "billing_error"; failed["agent_id"] = "child";
        out = pet::normalizeHook("claude", failed, now);
        QCOMPARE(out["kind"].toString(), "session_end"); QCOMPARE(out["session_id"].toString(), "child");
        QVERIFY(!out.contains("reason"));
        pet::Sessions sessions; qint64 stamp = now;
        auto apply = [&](QJsonObject in) { return sessions.apply(event("claude", in, ++stamp), stamp); };
        QVERIFY(apply(payload("UserPromptSubmit"))); QVERIFY(apply(payload("PreToolUse", "a")));
        failed.remove("agent_id"); failed["error_type"] = "billing_error";
        QVERIFY(apply(failed)); QCOMPARE(sessions.aggregate(stamp), "exhausted");
        QCOMPARE(sessions.records().first().reason, "billing");
    }
    void codexApprovalWithoutPreToolUseClears() {
        // apply_patch and MCP approvals can arrive with no PreToolUse; the tool's PostToolUse is the answer.
        pet::Sessions sessions; qint64 stamp = now;
        auto apply = [&](QJsonObject in) { return sessions.apply(event("codex", in, ++stamp), stamp); };
        QVERIFY(apply(payload("UserPromptSubmit")));
        QVERIFY(apply(payload("PermissionRequest"))); QCOMPARE(sessions.aggregate(stamp), "attention");
        QVERIFY(apply(payload("PostToolUse", "patch"))); QCOMPARE(sessions.aggregate(stamp), "thinking");
    }
#ifdef PET_TEST_NATIVE
    void additionalProviderTransport() {
#ifdef PET_TEST_POSIX
        QTemporaryDir temp("/tmp/agent-pet-XXXXXX");
#else
        QTemporaryDir temp;
#endif
        QVERIFY(temp.isValid());
        const auto previous = qgetenv("XDG_RUNTIME_DIR"); qputenv("XDG_RUNTIME_DIR", temp.path().toUtf8());
        pet::Receiver receiver; QString error; QVERIFY2(receiver.start(error), qPrintable(error));
        QVector<pet::Event> received;
        receiver.received = [&](const pet::Event &e) { received.append(e); };
        QProcess process;
        process.start(APP_PATH, {"hook", "--provider", "opencode"});
        QVERIFY(process.waitForStarted());
        process.write(R"({"type":"tool.execute.before","sessionID":"s","callID":"c","tool":"read","output":"PRIVATE"})");
        // The first start of a freshly built executable can be slow on Windows runners (scanned on first use),
        // so this allows the same 5 s as the other subprocess deliveries; it checks delivery, not speed.
        process.closeWriteChannel(); QVERIFY(process.waitForFinished(5000)); QCOMPARE(process.exitCode(), 0);
        QVERIFY(process.readAllStandardOutput().isEmpty()); QVERIFY(process.readAllStandardError().isEmpty());
        QTRY_COMPARE(received.size(), 1);
        QCOMPARE(received.first().provider, QString("opencode")); QCOMPARE(received.first().activity, QString("reading"));
        // A shell command reaches the hook process, which sends the pet only its class and risky bit.
        process.start(APP_PATH, {"hook", "--provider", "opencode"});
        QVERIFY(process.waitForStarted());
        process.write(R"({"type":"tool.execute.before","sessionID":"s","callID":"d","tool":"bash","command":"rm -rf PRIVATE"})");
        process.closeWriteChannel(); QVERIFY(process.waitForFinished(5000)); QCOMPARE(process.exitCode(), 0);
        QVERIFY(process.readAllStandardOutput().isEmpty()); QVERIFY(process.readAllStandardError().isEmpty());
        QTRY_COMPARE(received.size(), 2);
        QVERIFY(received.last().risky); QCOMPARE(received.last().activity, QString("editing")); QCOMPARE(received.last().tool, QString("d"));
        received.clear();
        QJsonObject config; int owned;
        QVERIFY(pet::mergeIntegration({}, "antigravity", APP_PATH, true, config, owned, error));
        const auto command = config["agent-pet-v1"].toObject()["PreToolUse"].toArray().first().toObject()
                                 ["hooks"].toArray().first().toObject()["command"].toString();
#ifdef PET_TEST_WINDOWS
        process.start("cmd.exe", {"/d", "/c", command});
#else
        process.start("/bin/sh", {"-c", command});
#endif
        QVERIFY(process.waitForStarted());
        process.write(R"({"conversationId":"s","stepIdx":7,"toolCall":{"name":"view_file"}})");
        process.closeWriteChannel(); QVERIFY(process.waitForFinished(5000)); QCOMPARE(process.exitCode(), 0);
        QCOMPARE(QJsonDocument::fromJson(process.readAllStandardOutput()).object(),
                 (QJsonObject{{"decision", "allow"}})); // Windows stdout uses CRLF.
        QVERIFY(process.readAllStandardError().isEmpty());
        QTRY_COMPARE(received.size(), 1);
        QCOMPARE(received.last().provider, QString("antigravity")); QCOMPARE(received.last().tool, QString("7"));
        qputenv("XDG_RUNTIME_DIR", previous);
    }
    void additionalProviderSetup() {
        QTemporaryDir temp; QVERIFY(temp.isValid());
        const QString executable = APP_PATH;
        QJsonObject report; QString error;
        QVERIFY(!pet::runIntegration("preview", "opencode", temp.filePath("relative.js"), "relative-pet", report, error));
        for (const auto &provider : {QString("opencode"), QString("antigravity")}) {
            const auto path = temp.filePath(provider + "/" + (provider == "opencode" ? "agent-pet.js" : "hooks.json"));
            QVERIFY2(pet::runIntegration("disable", provider, path, executable, report, error), qPrintable(error));
            QVERIFY(!QFileInfo::exists(QFileInfo(path).absolutePath()));
            QVERIFY2(pet::runIntegration("preview", provider, path, executable, report, error), qPrintable(error));
            QVERIFY(!QFileInfo::exists(path));
            QVERIFY2(pet::runIntegration("enable", provider, path, executable, report, error), qPrintable(error));
            QVERIFY(report["changed"].toBool());
            QVERIFY(pet::runIntegration("enable", provider, path, executable, report, error));
            QVERIFY(!report["changed"].toBool());
            QVERIFY2(pet::runIntegration("inspect", provider, path, executable, report, error), qPrintable(error));
            QCOMPARE(report["owned_handlers"].toInt(), report["expected_handlers"].toInt());
            QFile file(path); QVERIFY(file.open(QIODevice::ReadOnly)); const auto enabled = file.readAll(); file.close();
            QVERIFY(pet::runIntegration("disable", provider, path, executable, report, error));
            QVERIFY(pet::runIntegration("disable", provider, path, executable, report, error));
            QVERIFY2(pet::runIntegration("inspect", provider, path, executable, report, error), qPrintable(error));
            QCOMPARE(report["owned_handlers"].toInt(), 0);
            QVERIFY(file.open(QIODevice::WriteOnly)); file.write(provider == "opencode" ? enabled + "// User edit\n" : QByteArray("not json")); file.close();
            QVERIFY(!pet::runIntegration("enable", provider, path, executable, report, error));
            QVERIFY(!pet::runIntegration("disable", provider, path, executable, report, error));
            if (provider != "opencode") continue;
            // Unmodified bodies of earlier releases are recognized, and enable replaces them in place.
            const auto prefix = enabled.left(enabled.indexOf(";\n") + 2);
            for (const auto *previous : {"opencode-plugin-0.23.js", "opencode-plugin-0.18.js", "opencode-plugin-legacy.js"}) {
                QFile body(QString(PROVIDER_SOURCE_DIR) + "/" + previous); QVERIFY(body.open(QIODevice::ReadOnly));
                // A compiler reads the embedded body's line ends as \n, whatever the checkout wrote.
                auto text = body.readAll(); text.replace("\r\n", "\n");
                QVERIFY(file.open(QIODevice::WriteOnly)); file.write(prefix + text); file.close();
                QVERIFY2(pet::runIntegration("enable", provider, path, executable, report, error), qPrintable(error));
                QVERIFY(report["changed"].toBool());
                QVERIFY(file.open(QIODevice::ReadOnly)); QCOMPARE(file.readAll(), enabled); file.close();
            }
        }
        // A second OpenCode install (global and workspace) is named on preview, enable and inspect: OpenCode loads both.
        {
            const auto previousDir = qgetenv("OPENCODE_CONFIG_DIR");
            qputenv("OPENCODE_CONFIG_DIR", temp.filePath("global").toUtf8());
            const auto global = pet::integrationConfigPath("opencode");
            QCOMPARE(global, temp.filePath("global") + "/plugins/agent-pet.js");
            const auto workspace = temp.filePath("project") + "/.opencode/plugins/agent-pet.js";
            const QStringList projects{temp.filePath("project") + "/src/app"}; // A subfolder: OpenCode reads parents too.
            pet::IntegrationOptions options; options.workspaces = projects;
            QVERIFY2(pet::runIntegration("enable", "opencode", workspace, executable, report, error, options), qPrintable(error));
            QVERIFY(!report.contains("warning")); QVERIFY(!report.contains("other_plugins"));
            QVERIFY2(pet::runIntegration("preview", "opencode", {}, executable, report, error, options), qPrintable(error));
            QCOMPARE(report["other_plugins"].toArray(), QJsonArray{workspace});
            QVERIFY(report["warning"].toString().contains(workspace)); QVERIFY(report["warning"].toString().startsWith("Already"));
            QVERIFY2(pet::runIntegration("enable", "opencode", {}, executable, report, error, options), qPrintable(error));
            QVERIFY(report["changed"].toBool());
            QVERIFY(report["warning"].toString().contains(workspace)); QVERIFY(report["warning"].toString().startsWith("Also"));
            QVERIFY2(pet::runIntegration("inspect", "opencode", workspace, executable, report, error, options), qPrintable(error));
            QCOMPARE(report["other_plugins"].toArray(), QJsonArray{global});
            QCOMPARE(pet::otherOpenCodePlugins(global, projects), QStringList{workspace});
            QVERIFY(pet::otherOpenCodePlugins(global, {}).isEmpty()); // Without the project, only the current folder is searched.
            // The other plugin folder name counts too; a foreign agent-pet.js does not.
            const auto singular = temp.filePath("project") + "/.opencode/plugin/agent-pet.js";
            QVERIFY(QDir().mkpath(QFileInfo(singular).absolutePath()));
            QVERIFY(QFile::copy(workspace, singular));
            QCOMPARE(pet::otherOpenCodePlugins(global, projects), (QStringList{singular, workspace}));
            QFile foreignPlugin(singular); QVERIFY(foreignPlugin.open(QIODevice::WriteOnly)); foreignPlugin.write("export default {};\n"); foreignPlugin.close();
            QCOMPARE(pet::otherOpenCodePlugins(global, projects), QStringList{workspace});
            QVERIFY2(pet::runIntegration("disable", "opencode", workspace, executable, report, error, options), qPrintable(error));
            QVERIFY(!report.contains("warning"));
            QVERIFY2(pet::runIntegration("inspect", "opencode", {}, executable, report, error, options), qPrintable(error));
            QVERIFY(!report.contains("other_plugins")); QVERIFY(!report.contains("warning"));
            QVERIFY(pet::runIntegration("disable", "opencode", {}, executable, report, error));
            if (previousDir.isNull()) qunsetenv("OPENCODE_CONFIG_DIR"); else qputenv("OPENCODE_CONFIG_DIR", previousDir);
        }
        const QJsonObject foreign{{"type", "command"}, {"command", "echo foreign"}};
        const QJsonObject original{{"other-plugin", QJsonObject{{"Stop", QJsonArray{foreign}}}},
            {"agent-pet-v1", QJsonObject{{"Stop", QJsonArray{foreign}}, {"enabled", false}}}};
        QJsonObject enabled, disabled; int owned;
        QVERIFY(pet::mergeIntegration(original, "antigravity", executable, true, enabled, owned, error));
        QCOMPARE(enabled["other-plugin"], original["other-plugin"]);
        QCOMPARE(enabled["agent-pet-v1"].toObject()["enabled"], QJsonValue(false));
        QVERIFY(pet::mergeIntegration(enabled, "antigravity", executable, false, disabled, owned, error));
        QCOMPARE(owned, 5); QCOMPARE(disabled, original);
        const QJsonObject emptyForeign{{"agent-pet-v1", QJsonObject{}}, {"other-plugin", QJsonObject{}}};
        QVERIFY(pet::mergeIntegration(emptyForeign, "antigravity", executable, false, disabled, owned, error));
        QCOMPARE(disabled, emptyForeign);
    }
    void configurationPreservation() {
        for (const auto &provider : {QString("claude"), QString("codex")}) {
#ifdef PET_TEST_WINDOWS
            const QString executable = "C:/Users/Pet/AgentPet/agent-pet-cli.exe"; // Expressible in Codex's cmd.exe grammar.
#else
            const QString executable = "/tmp/Pet's folder/$(do-not-run)`x`/agent-pet";
#endif
            const QJsonObject foreign{{"type", "command"}, {"command", "echo agent-pet is not ours"}};
            const QJsonObject original{{"permissions", QJsonObject{{"allow", QJsonArray{"Read"}}}},
                {"hooks", QJsonObject{{"Stop", QJsonArray{QJsonObject{{"matcher", "*"}, {"hooks", QJsonArray{foreign}}}}}}}};
            QJsonObject enabled, again, disabled; int owned; QString error;
            QVERIFY2(pet::mergeIntegration(original, provider, executable, true, enabled, owned, error), qPrintable(error)); QCOMPARE(owned, 0);
            QVERIFY(pet::mergeIntegration(enabled, provider, executable, true, again, owned, error));
            QCOMPARE(owned, pet::hookEvents(provider).size()); QCOMPARE(again, enabled);
            QVERIFY(pet::mergeIntegration(enabled, provider, executable, false, disabled, owned, error)); QCOMPARE(disabled, original);
            QVERIFY(pet::mergeIntegration(disabled, provider, executable, false, again, owned, error)); QCOMPARE(disabled, again);
            // An unrelated handler sharing one of our groups survives removal.
            auto hooks = enabled["hooks"].toObject(); auto groups = hooks["PreToolUse"].toArray();
            auto group = groups[0].toObject(); auto handlers = group["hooks"].toArray(); handlers.append(foreign);
            group["hooks"] = handlers; groups[0] = group; hooks["PreToolUse"] = groups; enabled["hooks"] = hooks;
            QVERIFY(pet::mergeIntegration(enabled, provider, executable, false, disabled, owned, error));
            QCOMPARE(disabled["hooks"].toObject()["PreToolUse"].toArray()[0].toObject()["hooks"].toArray(), QJsonArray{foreign});
            QVERIFY(!pet::mergeIntegration(QJsonObject{{"hooks", "bad"}}, provider, executable, true, again, owned, error));
        }
    }
#endif
#ifdef PET_TEST_WINDOWS
    void windowsHookHandlers() {
        // Claude Code spawns exec-form handlers without a shell: nothing is quoted.
        QString error;
        const auto claude = pet::hookHandler("C:/Program Files/Agent Pet (x86)/agent-pet-cli.exe", "claude", error);
        QCOMPARE(claude["command"].toString(), QString("C:\\Program Files\\Agent Pet (x86)\\agent-pet-cli.exe"));
        QCOMPARE(claude["args"].toArray(), (QJsonArray{"hook", "--provider", "claude", "--registration", "agent-pet-v1"}));
        QVERIFY(pet::ownedHookHandler(claude, "claude")); QVERIFY(!pet::ownedHookHandler(claude, "codex"));
        auto extra = claude; extra["args"] = QJsonArray{"hook", "--provider", "claude", "--registration", "agent-pet-v1", "-x"};
        QVERIFY(!pet::ownedHookHandler(extra, "claude"));
        // Codex runs cmd.exe /c, where a quoted program never starts: a path with spaces needs a short name.
        const auto codex = pet::hookHandler("C:/Users/Pet/agent-pet-cli.exe", "codex", error);
        QCOMPARE(codex["command"].toString(), QString("C:\\Users\\Pet\\agent-pet-cli.exe hook --provider codex --registration agent-pet-v1"));
        QVERIFY(pet::ownedHookHandler(codex, "codex")); QVERIFY(!pet::ownedHookHandler(codex, "claude"));
        QVERIFY(pet::hookHandler("C:/No Such Folder/agent-pet-cli.exe", "codex", error).isEmpty()); QVERIFY(!error.isEmpty());
        QVERIFY(!pet::ownedHookHandler({{"type", "command"}, {"command", "\"C:\\x.exe\" hook --provider codex --registration agent-pet-v1"}}, "codex"));
        QVERIFY(!pet::ownedHookHandler({{"type", "command"}, {"command", "x.exe & y hook --provider codex --registration agent-pet-v1"}}, "codex"));
        // Hooks run the console companion; the pet itself is the GUI program.
        QTemporaryDir temp; QVERIFY(temp.isValid());
        for (const auto *name : {"agent-pet.exe", "agent-pet-cli.exe"}) { QFile file(temp.filePath(name)); QVERIFY(file.open(QIODevice::WriteOnly)); }
        QCOMPARE(pet::hookExecutable(temp.filePath("agent-pet.exe")), temp.filePath("agent-pet-cli.exe"));
        QCOMPARE(pet::hookExecutable(temp.filePath("agent-pet-cli.exe")), temp.filePath("agent-pet-cli.exe"));
    }
#endif
#ifdef PET_TEST_NATIVE
    void commandAndTransport() {
#ifdef PET_TEST_POSIX
        // Short, so the socket path fits sockaddr_un (104 bytes on macOS) under any TMPDIR.
        QTemporaryDir temp("/tmp/agent-pet-XXXXXX"); QVERIFY(temp.isValid());
#else
        QTemporaryDir temp; QVERIFY(temp.isValid()); // Selects a separate pipe, away from a running pet.
#endif
        const auto previous = qgetenv("XDG_RUNTIME_DIR"); qputenv("XDG_RUNTIME_DIR", temp.path().toUtf8());
        pet::Receiver receiver; QString error; QVERIFY2(receiver.start(error), qPrintable(error));
        QVector<pet::Event> received;
        receiver.received = [&](const pet::Event &e) { received.append(e); };
        const auto config = temp.path() + "/settings.json";
        auto run = [&](QStringList args, QByteArray input = {}) {
            QProcess proc; proc.start(APP_PATH, args);
            if (!proc.waitForStarted()) return QByteArray("FAILED");
            proc.write(input); proc.closeWriteChannel();
            if (!proc.waitForFinished(2000)) { proc.kill(); proc.waitForFinished(); return QByteArray("TIMEOUT"); }
            if (proc.exitCode() != 0) return QByteArray("REJECTED");
            return proc.readAllStandardOutput();
        };
        for (const auto &provider : {QString("claude"), QString("codex")}) {
            auto input = payload("UserPromptSubmit"); input["prompt"] = QString(20000, 'x');
            QCOMPARE(run({"hook", "--provider", provider}, QJsonDocument(input).toJson()), QByteArray());
        }
        QTRY_COMPARE(received.size(), 2);
#ifdef PET_TEST_POSIX
        QCOMPARE(received[0].kind, "prompt"); QCOMPARE(received[1].provider, "codex"); // One socket keeps send order.
#else
        // Events queued while the receiver is busy may arrive in either order on Windows, where each
        // waits on its own pipe instance; sessions order them by timestamp.
        QCOMPARE(received[0].kind, "prompt"); QCOMPARE(received[1].kind, "prompt");
        QCOMPARE((QSet<QString>{received[0].provider, received[1].provider}), (QSet<QString>{"claude", "codex"}));
#endif
        QCOMPARE(run({"hook", "--provider", "claude"}, "invalid"), QByteArray());
        auto result = run({"integration", "preview", "--provider", "claude", "--config", config});
        QVERIFY(QJsonDocument::fromJson(result).isObject()); QVERIFY(!QFile::exists(config));
        result = run({"integration", "enable", "--provider", "claude", "--config", config});
        QVERIFY(QJsonDocument::fromJson(result).object()["changed"].toBool());
        QFile file(config); QVERIFY(file.open(QIODevice::ReadOnly)); const auto original = file.readAll(); file.close();
        result = run({"integration", "enable", "--provider", "claude", "--config", config});
        QVERIFY(!QJsonDocument::fromJson(result).object()["changed"].toBool());
        QVERIFY(file.open(QIODevice::ReadOnly)); QCOMPARE(file.readAll(), original); file.close();
        result = run({"integration", "inspect", "--provider", "claude", "--config", config});
        QCOMPARE(QJsonDocument::fromJson(result).object()["owned_handlers"].toInt(), pet::hookEvents("claude").size());
        QVERIFY(file.open(QIODevice::WriteOnly | QIODevice::Truncate)); file.write("{broken"); file.close();
        QCOMPARE(run({"integration", "disable", "--provider", "claude", "--config", config}), QByteArray("REJECTED"));
        QVERIFY(file.open(QIODevice::ReadOnly)); QCOMPARE(file.readAll(), QByteArray("{broken")); file.close();
        // Disabling where no client is configured creates neither a file nor its directory.
        result = run({"integration", "disable", "--provider", "codex", "--config", temp.path() + "/absent/hooks.json"});
        QVERIFY(!QJsonDocument::fromJson(result).object()["changed"].toBool()); QVERIFY(!QFile::exists(temp.path() + "/absent"));
#ifdef PET_TEST_POSIX
        // Execute generated shell syntax with spaces, apostrophes and metacharacters.
        const auto link = temp.path() + "/Pet's $(false) `false`";
        QVERIFY(QFile::link(APP_PATH, link));
        const auto command = pet::hookHandler(link, "codex", error)["command"].toString();
        QProcess shell; shell.start("/bin/sh", {"-c", command}); QVERIFY(shell.waitForStarted());
        shell.write(QJsonDocument(payload("SessionStart")).toJson()); shell.closeWriteChannel(); QVERIFY(shell.waitForFinished(2000));
        QCOMPARE(shell.exitCode(), 0); QCOMPARE(shell.readAllStandardOutput(), QByteArray());
        QTRY_COMPARE(received.size(), 3);
#else
        // Run each handler the way its agent does, from a folder with spaces and an apostrophe:
        // Claude Code spawns the exec form directly, Codex runs cmd.exe /e:ON /v:OFF /d /c "<command>".
        QVERIFY(QDir(temp.path()).mkdir("Pet's folder"));
        const auto copy = temp.path() + "/Pet's folder/agent-pet-cli.exe";
        QVERIFY(QFile::copy(APP_PATH, copy));
        auto deliver = [&](const QString &program, const QStringList &arguments) {
            QProcess process; process.start(program, arguments); QVERIFY(process.waitForStarted());
            process.write(QJsonDocument(payload("SessionStart")).toJson()); process.closeWriteChannel(); QVERIFY(process.waitForFinished(5000));
            QCOMPARE(process.exitCode(), 0); QCOMPARE(process.readAllStandardOutput(), QByteArray());
        };
        const auto claude = pet::hookHandler(copy, "claude", error);
        QStringList arguments;
        for (const auto &argument : claude["args"].toArray()) arguments << argument.toString();
        deliver(claude["command"].toString(), arguments);
        QTRY_COMPARE(received.size(), 3);
        auto codex = pet::hookHandler(copy, "codex", error);
        if (codex.isEmpty()) { // This volume keeps no 8.3 names; such a folder is refused, a plain one works.
            QVERIFY(!error.isEmpty());
            QVERIFY(QFile::copy(APP_PATH, temp.path() + "/plain-agent-pet-cli.exe"));
            codex = pet::hookHandler(temp.path() + "/plain-agent-pet-cli.exe", "codex", error);
        }
        deliver("cmd.exe", {"/e:ON", "/v:OFF", "/d", "/c", codex["command"].toString()});
        QTRY_COMPARE(received.size(), 4);
#endif
        if (previous.isNull()) qunsetenv("XDG_RUNTIME_DIR"); else qputenv("XDG_RUNTIME_DIR", previous);
    }
#endif
};
QTEST_GUILESS_MAIN(ProviderTests)
#include "provider_tests.moc"
