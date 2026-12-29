#include "adapters.h"
#include "sessions/state.h"
#include <QCryptographicHash>
#include <QJsonArray>
#include <QJsonDocument>
#include <QRegularExpression>
#include <QUuid>
#include <cmath>

namespace pet {
static QJsonObject envelope(const QString &provider, const QString &session, const QString &kind, qint64 now) {
    if (session.isEmpty() || kind.isEmpty()) return {};
    return {{"version", 1}, {"provider", provider}, {"session_id", session}, {"kind", kind},
            {"timestamp_ms", now}, {"event_id", QUuid::createUuid().toString(QUuid::WithoutBraces)}};
}
static QString toolEventId(const QString &type, const QString &tool) {
    return QString::fromLatin1(QCryptographicHash::hash(QJsonDocument(QJsonArray{type, tool}).toJson(QJsonDocument::Compact),
                                                       QCryptographicHash::Sha256).toHex());
}
// The bundled plugin forwards only this small metadata contract, never message/tool content; a shell tool's
// command line arrives too, and only its risky bit and activity class leave this function.
QJsonObject normalizeOpenCode(const QJsonObject &in, qint64 now) {
    const auto type = in["type"].toString();
    QString kind;
    if (type == "session.created" || type == "session.updated") kind = "session_start";
    else if (type == "chat.message") kind = "prompt";
    else if (type == "tool.execute.before") kind = "tool_start";
    else if (type == "tool.execute.after") kind = "tool_end";
    else if (type == "tool.error") kind = "error";
    else if (type == "permission.asked" || type == "question.asked") kind = "attention";
    else if (type == "session.idle") kind = "turn_finished";
    else if (type == "session.error") kind = in["aborted"].toBool() ? "interrupt" : "turn_failed";
    else if (type == "session.deleted") kind = "session_end";
    auto out = envelope("opencode", in["sessionID"].toString(), kind, now);
    if (out.isEmpty()) return {};
    if (kind == "tool_start" || kind == "tool_end" || kind == "error") {
        const auto tool = in["callID"].toString();
        if (tool.isEmpty()) return {};
        out["tool_id"] = tool;
        out["event_id"] = toolEventId(type, tool);
        if (kind == "tool_start") {
            out["activity"] = toolActivity(in["tool"].toString());
            // A shell tool's command line is checked here and dropped, as in the Claude and Codex hooks.
            const auto line = in["command"].toString();
            if (destructiveCommand(line)) out["risky"] = true;
            if (out["activity"].toString() == "executing" && !line.trimmed().isEmpty()) out["activity"] = commandActivity(line);
        }
    }
    if (kind == "attention") {
        out["reason"] = type == "question.asked" ? "input" : "approval";
        if (!in["callID"].toString().isEmpty()) out["tool_id"] = in["callID"];
    }
    if (kind == "turn_failed") {
        // The plugin names only the quota categories (rate limit, out of credits); anything else stays a plain failure.
        const auto reason = in["reason"].toString();
        if (reason == "limit" || reason == "billing") out["reason"] = reason;
    }
    if (kind == "turn_finished" && !in["parentID"].toString().isEmpty()) out["kind"] = "session_end";
    if (!in["eventID"].toString().isEmpty()) out["event_id"] = in["eventID"];
    if (!in["parentID"].toString().isEmpty()) out["parent_id"] = in["parentID"];
    if (in["directory"].isString()) out["project_path"] = in["directory"];
    return out;
}
// Contract: https://antigravity.google/docs/hooks (reviewed 2026-12-29 for Antigravity CLI, `agy`, which replaced
// Gemini CLI). Only metadata leaves this function.
// A failed turn's error text is read here for its quota category only, as the OpenCode plugin does; the text stays.
// Antigravity reports a model quota or rate limit as HTTP 429 RESOURCE_EXHAUSTED, even with AI credits left.
static QString antigravityQuota(const QString &error) {
    const auto text = error.toLower();
    if (text.isEmpty()) return {};
    static const QRegularExpression billing(R"(\bbilling\b|\b(insufficient|out of|no remaining|no)\s+(ai\s+)?credits\b)");
    static const QRegularExpression limit(R"(resource[_ ]exhausted|\b429\b|too many requests|\bquota\b|rate[- ]?limit)");
    if (billing.match(text).hasMatch()) return "billing";
    if (limit.match(text).hasMatch()) return "limit";
    return {};
}
static bool firstInvocation(const QJsonObject &in) {
    // invocationNum is 0-indexed. Proto JSON can omit a zero, and an int64 can arrive as a string,
    // so a missing number counts as the first call of the turn.
    const auto value = in["invocationNum"];
    if (value.isUndefined() || value.isNull()) return true;
    if (value.isDouble()) return value.toDouble() == 0;
    bool ok = false;
    return value.isString() && value.toString().toLongLong(&ok) == 0 && ok;
}
QJsonObject normalizeAntigravity(const QJsonObject &in, qint64 now) {
    // The registered --event argument supplies the name; newer clients also send hookEventName.
    auto name = in["hook_event_name"].toString();
    if (name.isEmpty()) name = in["hookEventName"].toString();
    const auto call = in["toolCall"].toObject();
    // ask_question is the agent asking you something: it waits for input until its PostToolUse.
    const bool question = call["name"].toString().compare("ask_question", Qt::CaseInsensitive) == 0;
    QString kind;
    if (name == "SessionStart") kind = "session_start";
    // Later model calls are continuations, not new user turns. In particular they must
    // not clear overlapping/background tools or restart the observed turn timer.
    else if (name == "PreInvocation" && firstInvocation(in)) kind = "prompt";
    else if (name == "PreToolUse") kind = question ? "attention" : "tool_start";
    else if (name == "PostToolUse") kind = in["error"].toString().isEmpty() ? "tool_end" : "error";
    else if (name == "Stop") {
        // terminationReason is an upper-case enum (ERROR, USER_CANCELED, NO_TOOL_CALL, ...).
        const auto reason = in["terminationReason"].toString().toUpper();
        if (reason == "USER_CANCELED") kind = "interrupt";
        else if (reason == "ERROR" || reason == "MAX_TOKEN_BUDGET_EXCEEDED" || !in["error"].toString().isEmpty()) kind = "turn_failed";
        else kind = "turn_finished";
    }
    auto out = envelope("antigravity", in["conversationId"].toString(), kind, now);
    if (out.isEmpty()) return {};
    const auto paths = in["workspacePaths"].toArray();
    if (!paths.isEmpty() && paths.first().isString() && !paths.first().toString().isEmpty()) out["project_path"] = paths.first();
    // The agent's working directory labels a session with no workspace path (it is empty without a workspace too).
    else if (!in["cwd"].toString().isEmpty()) out["project_path"] = in["cwd"];
    // A subagent runs in its own conversation; rootConversationId names the top-level one.
    const auto root = in["rootConversationId"].toString();
    if (!root.isEmpty() && root != in["conversationId"].toString()) out["parent_id"] = root;
    if (kind == "tool_start" || kind == "tool_end" || kind == "error" || kind == "attention") {
        const auto step = in["stepIdx"];
        if (!step.isDouble() || step.toDouble() < 0 || step.toDouble() > 9007199254740991.0 ||
            std::floor(step.toDouble()) != step.toDouble()) return {};
        const auto id = QString::number(step.toDouble(), 'f', 0);
        out["tool_id"] = id;
        out["event_id"] = toolEventId(name, id);
        if (kind == "attention") out["reason"] = "input";
        if (kind == "tool_start") {
            out["activity"] = toolActivity(call["name"].toString());
            const auto line = call["args"].toObject()["CommandLine"].toString();
            if (destructiveCommand(line)) out["risky"] = true;
            if (out["activity"].toString() == "executing" && !line.trimmed().isEmpty()) out["activity"] = commandActivity(line);
        }
    }
    if (kind == "turn_failed") {
        // Running out of the turn's token budget is a usage limit; so is a quota error. Neither text is sent.
        const auto quota = in["terminationReason"].toString().toUpper() == "MAX_TOKEN_BUDGET_EXCEEDED"
            ? QString("limit") : antigravityQuota(in["error"].toString());
        if (!quota.isEmpty()) out["reason"] = quota;
    }
    const bool background = in["fullyIdle"].isBool() && !in["fullyIdle"].toBool();
    if (kind == "turn_finished" && background) out["waiting"] = true;
    // A finished subagent ends its own session and must not finish the parent's turn.
    else if (kind == "turn_finished" && out.contains("parent_id")) out["kind"] = "session_end";
    return out;
}
}
