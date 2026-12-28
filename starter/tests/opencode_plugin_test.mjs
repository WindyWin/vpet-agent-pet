import assert from "node:assert/strict";
import { readFile } from "node:fs/promises";
import childProcess from "node:child_process";
import { syncBuiltinESMExports } from "node:module";
import { EventEmitter } from "node:events";
import { Writable } from "node:stream";

const sent = [];
let unavailable = false;
childProcess.spawn = (executable, args, options) => {
  assert.equal(executable, "/a path/'with $symbols/pet");
  assert.deepEqual(args, ["hook", "--provider", "opencode", "--registration", "agent-pet-v1"]);
  assert.equal(options.shell, undefined);
  const child = new EventEmitter();
  child.kill = () => child.emit("close");
  child.stdin = new Writable({ write(data, encoding, done) {
    sent.push(JSON.parse(data)); done();
    queueMicrotask(() => unavailable ? child.emit("error", new Error("missing")) : child.emit("close"));
  } });
  return child;
};
syncBuiltinESMExports();
const source = "const executable = " + JSON.stringify("/a path/'with $symbols/pet") + ";\n" + await readFile(process.argv[2], "utf8");
const { default: plugin } = await import("data:text/javascript;base64," + Buffer.from(source).toString("base64"));
assert.equal(plugin.id, "agent-pet");
assert.equal(typeof plugin.setup, "function");
assert.equal(typeof plugin.server, "function");
const flush = () => new Promise(resolve => setTimeout(resolve, 30));
let slice = 0;
const types = () => sent.slice(slice).map(e => e.type);

// V1 hook object (server()) — unchanged surface for OpenCode 1.
const hooks = await plugin.server({ directory: "/repo" });
await hooks["chat.message"]({ sessionID: "parent", messageID: "m1" }, { message: "PRIVATE" });
await hooks["tool.execute.before"]({ sessionID: "parent", callID: "a", tool: "read" }, { args: "PRIVATE" });
await hooks["tool.execute.before"]({ sessionID: "parent", callID: "b", tool: "bash" }, { args: "PRIVATE" });
await hooks.event({ event: { type: "message.part.updated", properties: {
  part: { type: "tool", sessionID: "parent", callID: "a", state: { status: "error", error: "PRIVATE" } },
} } });
await hooks.event({ event: { type: "permission.asked", properties: { sessionID: "parent", tool: { callID: "b" }, patterns: ["PRIVATE"] } } });
await hooks["tool.execute.after"]({ sessionID: "parent", callID: "b", args: "PRIVATE" }, { output: "PRIVATE" });
await hooks.event({ event: { type: "session.error", properties: { sessionID: "parent", error: { name: "MessageAbortedError", data: "PRIVATE" } } } });
await hooks.event({ event: { type: "session.idle", properties: { sessionID: "parent" } } });
await flush();
assert.deepEqual(types(), ["session.updated", "chat.message", "tool.execute.before", "tool.execute.before",
  "tool.error", "permission.asked", "tool.execute.after", "session.error"]);
assert.equal(sent.at(-1).aborted, true);
assert.equal(JSON.stringify(sent).includes("PRIVATE"), false);
assert.equal(sent.at(-1).directory, "/repo");
await hooks.event({ event: { type: "session.created", properties: { info: { id: "child", parentID: "parent", title: "PRIVATE" } } } });
await hooks.event({ event: { type: "session.idle", properties: { sessionID: "child" } } });
await flush();
assert.equal(sent.at(-1).parentID, "parent");
await hooks["chat.message"]({ sessionID: "parent", messageID: "m2" });
await hooks.event({ event: { type: "session.idle", properties: { sessionID: "parent" } } });
await flush();
assert.equal(sent.at(-1).type, "session.idle");
slice = sent.length;
unavailable = true;
await hooks["chat.message"]({ sessionID: "parent" });
await flush(); // Failed sends never reject callbacks or stop the queue.
assert.equal(sent.at(-1).type, "chat.message");
const count = sent.length;
await hooks.event({ event: { type: "message.part.updated", properties: { part: { type: "text", text: "PRIVATE" } } } });
await hooks["chat.message"]({});
await flush();
assert.equal(sent.length, count);
await hooks.event({ event: { type: "permission.updated", properties: { sessionID: "legacy", callID: "c", title: "PRIVATE" } } });
await flush();
assert.equal(sent.at(-1).type, "permission.asked");
assert.equal(sent.at(-1).callID, "c");
assert.equal(JSON.stringify(sent).includes("PRIVATE"), false);
slice = sent.length;
unavailable = false;

// V1 quota stops: only the HTTP status decides, and only the reason leaves the plugin.
await hooks["chat.message"]({ sessionID: "v1quota", messageID: "q1" });
await hooks.event({ event: { type: "session.error", properties: { sessionID: "v1quota",
  error: { name: "APIError", data: { message: "PRIVATE", statusCode: 429, isRetryable: true, responseBody: "PRIVATE" } } } } });
await hooks.event({ event: { type: "session.idle", properties: { sessionID: "v1quota" } } }); // Still a failure.
await hooks["chat.message"]({ sessionID: "v1quota", messageID: "q2" });
await hooks.event({ event: { type: "session.error", properties: { sessionID: "v1quota",
  error: { name: "APIError", data: { message: "PRIVATE", statusCode: 402, isRetryable: false } } } } });
await hooks.event({ event: { type: "session.error", properties: { sessionID: "v1quota",
  error: { name: "APIError", data: { message: "PRIVATE", statusCode: 500, isRetryable: true } } } } });
await hooks.event({ event: { type: "session.error", properties: { sessionID: "v1quota",
  error: { name: "ProviderAuthError", data: { providerID: "x", message: "PRIVATE" } } } } });
await flush();
const v1quota = sent.slice(slice).filter(e => e.type === "session.error");
assert.deepEqual(types(), ["session.updated", "chat.message", "session.error", "session.updated", "chat.message",
  "session.error", "session.error", "session.error"]);
assert.deepEqual(v1quota.map(e => e.reason), ["limit", "billing", undefined, undefined]);
assert.deepEqual(v1quota.map(e => e.aborted), [false, false, false, false]);
assert.equal(JSON.stringify(sent).includes("PRIVATE"), false);
slice = sent.length;

// V2 setup(ctx) — OpenCode 2 plugin surface with a fake context.
const registrations = { prompt: null, before: null, after: null };
const signals = [];
const feed = [];
const ctx = {
  location: { directory: "/repo" },
  session: { hook: async (name, callback) => { registrations.prompt = callback; } },
  tool: { hook: async (name, callback) => {
    if (name === "execute.before") registrations.before = callback;
    else registrations.after = callback;
  } },
  event: { subscribe: (options) => {
    signals.push(options.signal);
    return (async function* () {
      for (;;) {
        while (!feed.length) {
          if (options.signal.aborted) return;
          await new Promise(resolve => setImmediate(resolve));
        }
        if (options.signal.aborted) return;
        yield feed.shift();
      }
    })();
  } },
};
const cleanup = await plugin.setup(ctx);
assert.equal(typeof cleanup, "function");
const push = async (event) => { feed.push(event); await flush(); await flush(); };
await push({ id: "e1", type: "session.created", location: { directory: "/vault" },
  data: { sessionID: "v2s", parentID: "root", title: "PRIVATE" } });
await push({ id: "e1", type: "session.created", location: { directory: "/vault" },
  data: { sessionID: "v2s", parentID: "root", title: "PRIVATE" } }); // A duplicate event id forwards once.
await push({ id: "e2", type: "session.execution.succeeded", data: { sessionID: "v2root" } });
await push({ id: "e3", type: "session.execution.failed", data: { sessionID: "v2fail", error: { type: "provider.quota" } } });
await push({ id: "e4", type: "session.execution.succeeded", data: { sessionID: "v2fail" } }); // Errors suppress idle.
await push({ id: "e5", type: "session.execution.interrupted", data: { sessionID: "v2int" } });
await push({ id: "e6", type: "permission.asked", data: { sessionID: "v2s", source: { id: "call9" }, resources: ["PRIVATE"] } });
await push({ id: "e7", type: "form.created", data: { sessionID: "v2s", form: { callID: "callf" } } });
await registrations.prompt({ sessionID: "v2s", messageID: "msg9" });
await registrations.before({ sessionID: "v2s", id: "call9", tool: "read", input: "PRIVATE" });
await registrations.after({ sessionID: "v2s", id: "call9", error: "PRIVATE" });
await flush();
assert.deepEqual(types(), ["session.created", "session.idle", "session.error", "session.error", "permission.asked",
  "question.asked", "session.updated", "chat.message", "tool.execute.before", "tool.error", "tool.execute.after"]);
assert.equal(JSON.stringify(sent).includes("PRIVATE"), false);
const first = (type) => sent.slice(slice).find(e => e.type === type);
const last = (type) => [...sent].reverse().find(e => e.type === type);
assert.equal(first("session.created").directory, "/vault"); // The session location overrides the plugin location.
assert.equal(first("session.created").parentID, "root");
assert.equal(first("session.idle").sessionID, "v2root");
assert.equal(first("session.error").aborted, false); // Failed execution is a failure, not an interruption.
const errors = sent.slice(slice).filter(e => e.type === "session.error");
assert.equal(errors.at(-1).aborted, true); // Interrupted execution reports aborts like the V1 flag.
assert.equal(errors.at(-1).sessionID, "v2int");
assert.equal(first("permission.asked").callID, "call9"); // The V2 source id carries the tool call id.
assert.equal(first("question.asked").callID, "callf");
assert.equal(first("session.updated").directory, "/repo");
assert.equal(last("tool.execute.before").tool, "read");
assert.equal(last("tool.execute.before").callID, "call9");
assert.equal(last("tool.execute.after").callID, "call9");
assert.equal(first("session.error").reason, "billing"); // provider.quota: out of credits.
assert.equal(errors.at(-1).reason, undefined);

// V2 quota stops. A long rate-limit wait shows the stop once while OpenCode keeps retrying; a short one does not.
slice = sent.length;
const failure = (type) => ({ type, message: "PRIVATE", status: 429, response: { body: "PRIVATE" } });
const retry = (id, sessionID, wait, type = "provider.rate-limit") => ({ id, type: "session.retry.scheduled", created: 1000,
  data: { sessionID, assistantMessageID: "m", attempt: 2, at: 1000 + wait, error: failure(type) } });
await registrations.prompt({ sessionID: "v2q", messageID: "q1" });
await push(retry("r1", "v2q", 4000)); // A short wait passes unnoticed.
await push(retry("r2", "v2q", 120000)); // A long wait is a stop.
await push(retry("r3", "v2q", 300000)); // Repeated retries report it once.
await push({ id: "r4", type: "session.execution.failed", data: { sessionID: "v2q", error: failure("provider.rate-limit") } });
await push({ id: "r5", type: "session.execution.succeeded", data: { sessionID: "v2q" } }); // Failed: no finish.
await flush();
assert.deepEqual(types(), ["session.updated", "chat.message", "session.error"]);
assert.equal(sent.at(-1).reason, "limit");
assert.equal(sent.at(-1).aborted, false);
assert.equal(sent.at(-1).eventID, "r2");
slice = sent.length;
// A retry that succeeds still finishes the turn, and a later stop in the same session shows again.
await registrations.prompt({ sessionID: "v2q", messageID: "q2" });
await push(retry("r6", "v2q", 60000));
await registrations.before({ sessionID: "v2q", id: "call1", tool: "read" }); // Work resumed.
await push(retry("r7", "v2q", 60000));
await push({ id: "r8", type: "session.execution.succeeded", data: { sessionID: "v2q" } });
await push(retry("r9", "v2q", 60000, "provider.auth")); // Not a quota category.
await push(retry("r10", "v2q", 60000, "provider.quota"));
await push({ id: "r11", type: "session.execution.failed", data: { sessionID: "v2q", error: failure("provider.auth") } });
await flush();
assert.deepEqual(types(), ["session.updated", "chat.message", "session.error", "tool.execute.before", "session.error",
  "session.idle", "session.error", "session.error"]);
const v2quota = sent.slice(slice).filter(e => e.type === "session.error");
assert.deepEqual(v2quota.map(e => e.reason), ["limit", "limit", "billing", undefined]);
assert.equal(JSON.stringify(sent).includes("PRIVATE"), false);

// Shell tools: only the command line of bash (OpenCode 1) or shell (OpenCode 2) reaches the hook, which keeps only
// the risky bit and the activity class. Other tools' input, and every other event, carry no command.
slice = sent.length;
await hooks["tool.execute.before"]({ sessionID: "cmd", callID: "s1", tool: "bash" }, { args: { command: "rm -rf build", description: "PRIVATE" } });
await hooks["tool.execute.before"]({ sessionID: "cmd", callID: "s2", tool: "read" }, { args: { command: "PRIVATE", filePath: "PRIVATE" } });
await hooks["tool.execute.before"]({ sessionID: "cmd", callID: "s3", tool: "bash" }, { args: { command: 42 } });
await hooks["tool.execute.before"]({ sessionID: "cmd", callID: "s4", tool: "bash" }, {});
await registrations.before({ sessionID: "cmd", id: "s5", tool: "shell", input: { command: "grep -rn x .", workdir: "PRIVATE" } });
await registrations.before({ sessionID: "cmd", id: "s6", tool: "write", input: { command: "PRIVATE", content: "PRIVATE" } });
await registrations.before({ sessionID: "cmd", id: "s7", tool: "shell", input: { command: "echo " + "x".repeat(9000) } });
await registrations.after({ sessionID: "cmd", id: "s5", tool: "shell", input: { command: "grep -rn x ." } });
await flush();
const starts = sent.slice(slice).filter(e => e.type === "tool.execute.before");
assert.deepEqual(starts.map(e => e.callID), ["s1", "s2", "s3", "s4", "s5", "s6", "s7"]);
assert.deepEqual(starts.map(e => e.command), ["rm -rf build", undefined, undefined, undefined, "grep -rn x .", undefined, undefined]);
assert.equal(starts.at(-1).tool, "shell"); // Too long for one message: the start still goes, without its command.
assert.equal(sent.slice(slice).filter(e => e.type !== "tool.execute.before").some(e => "command" in e), false);
assert.equal(JSON.stringify(sent).includes("PRIVATE"), false);

slice = sent.length;
unavailable = true;
await registrations.prompt({ sessionID: "v2s" });
await flush(); // Failed sends never reject callbacks or stop the queue.
assert.equal(sent.at(-1).type, "chat.message");
unavailable = false;
await cleanup();
assert.equal(signals.length, 1);
assert.equal(signals[0].aborted, true);

// Two copies (a global and a workspace install) are separate modules in one process. The first to forward for a
// directory keeps it, so each callback and event reaches the pet once; another directory can go to the other copy.
const { default: second } = await import("data:text/javascript;base64," + Buffer.from(source + "\n// second copy\n").toString("base64"));
assert.notEqual(second, plugin);
slice = sent.length;
const workspace = await second.server({ directory: "/both" });
const global = await plugin.server({ directory: "/both" });
await workspace["chat.message"]({ sessionID: "dup", messageID: "d1" });
await global["chat.message"]({ sessionID: "dup", messageID: "d1" });
await global["tool.execute.before"]({ sessionID: "dup", callID: "t1", tool: "read" }, {});
await workspace["tool.execute.before"]({ sessionID: "dup", callID: "t1", tool: "read" }, {});
await global.event({ event: { type: "session.idle", properties: { sessionID: "dup" } } });
await workspace.event({ event: { type: "session.idle", properties: { sessionID: "dup" } } });
const elsewhere = await plugin.server({ directory: "/global-only" });
await elsewhere["chat.message"]({ sessionID: "solo", messageID: "s1" });
await flush();
// Each copy has its own queue, so only the order within a directory is kept.
const inDirectory = (directory) => sent.slice(slice).filter(e => e.directory === directory).map(e => e.type);
assert.deepEqual(inDirectory("/both"), ["session.updated", "chat.message", "tool.execute.before", "session.idle"]);
assert.deepEqual(inDirectory("/global-only"), ["session.updated", "chat.message"]);
assert.equal(sent.length - slice, 6);
// OpenCode 2: both copies see the server-wide stream; the copy that owns the event's directory forwards it, even when
// the other copy reads it first, and an unloaded copy's directories pass to the one still loaded.
slice = sent.length;
const feeds = [[], []];
const context = (index, directory) => ({
  location: { directory },
  session: { hook: async () => {} },
  tool: { hook: async () => {} },
  event: { subscribe: (options) => (async function* () {
    for (;;) {
      while (!feeds[index].length) {
        if (options.signal.aborted) return;
        await new Promise(resolve => setImmediate(resolve));
      }
      yield feeds[index].shift();
    }
  })() },
});
const stopFirst = await plugin.setup(context(0, "/v2-global"));
const stopSecond = await second.setup(context(1, "/both"));
const both = async (event) => { feeds[0].push(event); feeds[1].push(event); await flush(); await flush(); };
await both({ id: "w1", type: "session.idle", location: { directory: "/both" }, data: { sessionID: "dup" } });
await both({ id: "w2", type: "session.idle", location: { directory: "/v2-global" }, data: { sessionID: "solo" } });
assert.deepEqual(sent.slice(slice).map(e => [e.eventID, e.directory]), [["w1", "/both"], ["w2", "/v2-global"]]);
await stopSecond();
await stopFirst();
const reload = await second.server({ directory: "/v2-global" });
await reload["chat.message"]({ sessionID: "solo", messageID: "s2" });
await flush();
assert.equal(sent.at(-1).type, "chat.message");
assert.equal(sent.at(-1).directory, "/v2-global");

console.log("OpenCode plugin metadata, shell commands, duplicate copies, ordering, child identity, interruption, quota stops and absent executable checks passed");
