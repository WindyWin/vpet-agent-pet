// Agent Pet OpenCode bridge v2. Managed by agent-pet integration.
// Serves the OpenCode 2 setup(ctx) API; OpenCode 1 (>= 1.18.29) ignores setup()
// and loads the V1 hook object from server(). Both paths forward only this
// metadata contract to "agent-pet hook --provider opencode", never content. The one
// exception is a shell tool's command line: the hook reads it to set the risky bit and
// the activity class, as it does for Claude Code and Codex, and drops it there.
import { spawn } from "node:child_process";

const parents = new Map();
const failed = new Set();
// Serialize callbacks without holding up the agent. Bound both queue size and child lifetime.
let queue = Promise.resolve();
let pending = 0;
// Copies installed in more than one place (globally and in a workspace) are separate modules
// in one OpenCode process, and each would forward every notice. They share this registry:
// the first copy that forwards for a directory keeps that directory until it unloads.
const shared = (globalThis[Symbol.for("agent-pet.opencode")] ??= { owners: new Map(), seen: new Set() });
const copy = Symbol("agent-pet copy");
let instances = 0;
const owns = (directory) => {
  const owner = shared.owners.get(directory);
  if (owner !== undefined) return owner === copy;
  if (shared.owners.size >= 1024) shared.owners.delete(shared.owners.keys().next().value);
  shared.owners.set(directory, copy);
  return true;
};
const release = () => {
  for (const [directory, owner] of shared.owners) if (owner === copy) shared.owners.delete(directory);
};
// One server reconciles this plugin once per active location, and every instance
// subscribes to the server-wide event stream, so identical events arrive several
// times. Instances and copies share seen, which keeps one forwarding each.
const seen = shared.seen;
// The quota reason last shown per session, so OpenCode's repeated retries report a stop once.
const limited = new Map();
// OpenCode 2 retries a rate limit up to ten times and waits as long as the provider asks, up to
// 15 minutes a try. A wait this long is a quota stop worth showing; shorter ones usually pass.
const LONG_WAIT_MS = 30000;
// Shell tools: OpenCode 1 calls it bash, OpenCode 2 shell. Their input's command string is the only
// tool input that leaves the plugin, and only to the local hook process.
const SHELL_TOOLS = new Set(["bash", "shell"]);
const shellCommand = (tool, input) =>
  SHELL_TOOLS.has(tool) && input && typeof input === "object" && typeof input.command === "string" && input.command
    ? input.command : undefined;

const send = (type, sessionID, fields = {}, directory = "") => {
  if (typeof sessionID !== "string" || !sessionID || pending >= 128 || !owns(directory)) return;
  let data = JSON.stringify({ type, sessionID, directory, parentID: parents.get(sessionID), ...fields });
  // A command line too long for one message is left out: the tool still starts, as plain shell work.
  if (Buffer.byteLength(data) > 8192 && fields.command !== undefined) {
    const { command, ...rest } = fields;
    data = JSON.stringify({ type, sessionID, directory, parentID: parents.get(sessionID), ...rest });
  }
  if (Buffer.byteLength(data) > 8192) return;
  pending++;
  queue = queue.then(() => new Promise((resolve) => {
    let child;
    let timer;
    const done = () => { clearTimeout(timer); resolve(); };
    try {
      child = spawn(executable, ["hook", "--provider", "opencode", "--registration", "agent-pet-v1"],
        { stdio: ["pipe", "ignore", "ignore"], windowsHide: true });
      timer = setTimeout(() => { child.kill(); done(); }, 500);
      child.once("error", done);
      child.once("close", done);
      child.stdin.on("error", () => {});
      child.stdin.end(data);
    } catch { done(); }
  })).catch(() => {}).finally(() => { pending--; });
};

const observeMessage = (sessionID, messageID, directory) => {
  failed.delete(sessionID); limited.delete(sessionID);
  send("session.updated", sessionID, {}, directory); // Restored sessions can autostart the pet too.
  send("chat.message", sessionID, { eventID: messageID }, directory);
};

// Every failure lands in one bounded set; the oldest entry goes first.
const markFailed = (sessionID) => {
  if (failed.size >= 1024) failed.delete(failed.values().next().value);
  failed.add(sessionID);
};

// Only the quota category leaves the plugin: never the provider's message, status or body.
// OpenCode 2 types its session errors; OpenCode 1 gives an APIError with the HTTP status.
const quotaReason = (error) => {
  if (!error || typeof error !== "object") return undefined;
  if (error.type === "provider.rate-limit") return "limit";
  if (error.type === "provider.quota") return "billing";
  if (error.name === "APIError") {
    const status = error.data?.statusCode;
    if (status === 429) return "limit";
    if (status === 402) return "billing";
  }
  return undefined;
};

// A quota stop is a failed turn with a reason. Reported once per session and reason until work resumes.
const reportQuota = (sessionID, reason, eventID, directory) => {
  if (typeof sessionID !== "string" || limited.get(sessionID) === reason) return;
  if (limited.size >= 1024 && !limited.has(sessionID)) limited.delete(limited.keys().next().value);
  limited.set(sessionID, reason);
  send("session.error", sessionID, { aborted: false, reason, eventID }, directory);
};

// One dispatch for both public event shapes: OpenCode 2 wraps payload fields in
// `data` and covers session lifecycle/errors with the execution events; OpenCode 1
// uses `properties` plus session.created/updated/idle/error and question.asked.
const dispatch = (event, fallbackDirectory) => {
  if (!event || typeof event.type !== "string") return;
  const directory = event.location?.directory ?? fallbackDirectory;
  // Another copy forwards this directory's events; leaving the ID unseen lets it.
  if (!owns(directory)) return;
  if (typeof event.id === "string" && event.id) {
    if (seen.has(event.id)) return;
    seen.add(event.id);
    if (seen.size > 1024) seen.delete(seen.keys().next().value);
  }
  const p = event.data ?? event.properties ?? {};
  const sessionID = p.sessionID ?? p.info?.id;
  if (event.type === "session.created" || event.type === "session.updated") {
    const parentID = p.info?.parentID ?? p.parentID;
    if (typeof parentID === "string" && parentID) {
      if (parents.size >= 1024) parents.delete(parents.keys().next().value);
      parents.set(sessionID, parentID);
    }
    send(event.type, sessionID, { eventID: event.id }, directory);
  } else if (event.type === "session.deleted") {
    send(event.type, sessionID, { eventID: event.id }, directory);
    parents.delete(sessionID); failed.delete(sessionID); limited.delete(sessionID);
  } else if (event.type === "session.error") {
    markFailed(sessionID);
    const reason = quotaReason(p.error);
    if (reason) reportQuota(sessionID, reason, event.id, directory);
    else send(event.type, sessionID, { aborted: p.error?.name === "MessageAbortedError", eventID: event.id }, directory);
  } else if (event.type === "session.idle") {
    // An idle notification after an error/abort must not announce successful completion.
    if (!failed.has(sessionID)) send(event.type, sessionID, { eventID: event.id }, directory);
    limited.delete(sessionID);
  } else if (event.type === "session.execution.succeeded") {
    if (!failed.has(sessionID)) send("session.idle", sessionID, { eventID: event.id }, directory);
    limited.delete(sessionID);
  } else if (event.type === "session.execution.failed") {
    markFailed(sessionID);
    // After a long retry already showed the stop, the final failure of the same kind repeats nothing.
    const reason = quotaReason(p.error);
    if (reason) reportQuota(sessionID, reason, event.id, directory);
    else send("session.error", sessionID, { aborted: false, eventID: event.id }, directory);
  } else if (event.type === "session.retry.scheduled") {
    // OpenCode is still trying: the turn is not failed, so idle stays allowed when a retry succeeds.
    const reason = quotaReason(p.error);
    const wait = typeof p.at === "number" && typeof event.created === "number" ? p.at - event.created : 0;
    if (reason && wait >= LONG_WAIT_MS) reportQuota(sessionID, reason, event.id, directory);
  } else if (event.type === "session.execution.interrupted") {
    markFailed(sessionID);
    send("session.error", sessionID, { aborted: true, eventID: event.id }, directory);
  } else if (event.type === "permission.asked" || event.type === "permission.updated") {
    // The legacy SDK calls permission requests "updated" and keeps callID at the top
    // level; OpenCode 2 puts it under source.id for tool actions.
    send(event.type === "permission.updated" ? "permission.asked" : event.type, sessionID,
      { callID: p.tool?.callID ?? p.source?.id ?? p.callID, eventID: event.id }, directory);
  } else if (event.type === "permission.replied") {
    // Approval or rejection happens through later activity; the pet does not need the reply.
  } else if (event.type === "question.asked") {
    send(event.type, sessionID, { callID: p.tool?.callID ?? p.callID, eventID: event.id }, directory);
  } else if (event.type === "form.created") {
    // OpenCode 2 merges questions into the form API; the pet keeps the V1 meaning.
    send("question.asked", p.sessionID ?? p.form?.sessionID, { callID: p.form?.callID, eventID: event.id }, directory);
  } else if (event.type === "message.part.updated") {
    const part = p.part;
    if (part?.type === "tool" && part.state?.status === "error")
      send("tool.error", part.sessionID, { callID: part.callID }, directory);
  }
};

export default {
  id: "agent-pet",
  async setup(ctx) {
    const directory = (ctx && ctx.location && ctx.location.directory) || "";
    instances++;
    await ctx.session.hook("prompt", (event) => {
      observeMessage(event.sessionID, event.messageID, directory);
    });
    await ctx.tool.hook("execute.before", (event) => {
      limited.delete(event.sessionID); // Work resumed after a quota stop.
      send("tool.execute.before", event.sessionID,
        { callID: event.id, tool: event.tool, command: shellCommand(event.tool, event.input) }, directory);
    });
    await ctx.tool.hook("execute.after", (event) => {
      // Mirror the V1 order: a failed tool reports the error before the completion note.
      if (event.error) send("tool.error", event.sessionID, { callID: event.id }, directory);
      send("tool.execute.after", event.sessionID, { callID: event.id }, directory);
    });
    const controller = new AbortController();
    void (async () => {
      for await (const event of ctx.event.subscribe({ signal: controller.signal })) dispatch(event, directory);
    })().catch(() => {});
    return () => {
      controller.abort();
      // Once its last instance unloads, this copy's directories pass to a copy still loaded.
      if (--instances === 0) release();
    };
  },
  server(input) {
    const directory = (input && input.directory) || "";
    return {
      "chat.message": async (message) => {
        observeMessage(message.sessionID, message.messageID, directory);
      },
      "tool.execute.before": async (call, output) => {
        limited.delete(call.sessionID);
        send("tool.execute.before", call.sessionID,
          { callID: call.callID, tool: call.tool, command: shellCommand(call.tool, output && output.args) }, directory);
      },
      "tool.execute.after": async (call) => {
        send("tool.execute.after", call.sessionID, { callID: call.callID }, directory);
      },
      event: async ({ event }) => dispatch(event, directory),
    };
  },
};
