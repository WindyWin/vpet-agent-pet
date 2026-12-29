# 0041 — Provider registry, OpenCode and Antigravity

Status: Accepted; live compatibility experimental.

## Context

The event engine was reusable, but validation, display names and settings assumed
two providers. Setup assumed both used the same hook-group JSON structure.
OpenCode uses JS/TS plugins; Antigravity uses named hook definitions and camelCase
payloads. Neither should be forced into the existing clients' configuration schema.

## Decision

Use a compiled provider registry with IDs, names, normalizers, setup formats and
hook names. The wire envelope and pet behavior remain shared. Keep the existing
Claude/Codex adapter; give the new clients independent metadata mappings.

Embed a dependency-free OpenCode plugin in the executable. Setup owns one complete
generated file, recognizes it by exact generated content (including its executable
path), refuses edited/foreign files and removes only that file on disable. The
plugin uses an argument-array spawn, serializes sends in a bounded queue, ignores
delivery failures, and caps each child at 500 ms. It forwards metadata only to
`hook`, retaining existing host capture and autostart. No additional Node runtime
is required by Agent Pet; the plugin runs in OpenCode's runtime.

Antigravity owns marked commands inside the `agent-pet-v1` namespace, preserving
foreign namespaces and handlers. Register `--event` because the native payload
does not identify the event. Correlate tools by conversation plus step index;
only invocation zero maps to a new observed turn, so model continuations do not
clear active tools. Stop with background work maps to waiting. Hooks return the
documented neutral JSON response (`allow`, never `auto_approve`, for PreToolUse;
`stop` for Stop; `{}` otherwise), including when the pet is unavailable. Existing
providers retain silent callbacks.

One generated OpenCode file serves both plugin APIs: OpenCode 1 (>= 1.18.29)
loads the hook object from `server()`, OpenCode 2 loads `{ id, setup(ctx) }` and
uses the prompt hook, the tool hooks and the public event subscription. The
OpenCode 2 stream renames session results to execution events, moves the
permission call ID to the source entry, reports questions as forms and delivers
every public event to each reconciled plugin instance; the bridge keeps the
OpenCode 1 vocabulary toward the pet and forwards each event ID once.

## Consequences

Adding providers no longer requires changing protocol validation or settings rows.
New setup formats can reuse the existing bounded reads, writer lock, external-edit
check and atomic save. The JavaScript bridge has a separate optional Node test.
An edited bridge is intentionally not overwritten; upgrade migration is limited to
byte-exact bodies of released versions, which `enable` replaces in place.

Full feature parity is not claimed: Antigravity has no general permission-request,
session-end or child identity callback in the inspected contract. The reset of
invocation numbers across turns and step identity across concurrent tools need
live acceptance. OpenCode's failure followed by idle is suppressed until a new
chat message. Neither integration promises precise IDE conversation selection,
remote transport or discovery of sessions that send no callbacks. Installers'
existing Claude/Codex prompts remain; new integrations are available from Settings
or the CLI.

## Validation

### Contract review — 2026-10-14

- [OpenCode plugin documentation](https://opencode.ai/docs/plugins/); locally
  installed OpenCode CLI 1.19.0 and `@opencode-ai/plugin`/SDK declarations from
  the user's OpenCode installation (plugin package 1.18.1).
- [Antigravity hook documentation](https://antigravity.google/docs/hooks), including
  named configuration, `conversationId`, `stepIdx`, `invocationNum`, `fullyIdle`
  and required hook responses. Antigravity is not installed on this host.
- Automated fixtures are synthetic, not captured live payloads. Tests cover
  normalization, privacy, concurrent tools, interruption, child identity, setup
  idempotence, foreign configuration preservation, edited plugin refusal, and
  subprocess delivery through the real local transport.
- Live authenticated agent sessions and Windows/macOS execution remain pending.

### Duplicate installs — 2026-12-27

Issue #181: a global and a workspace copy of the plugin both load and each forwarded every notice. `preview`,
`enable` and `inspect` now report any other Agent Pet plugin OpenCode would load (`other_plugins`, `warning`),
looking in the global `plugin`/`plugins` folders and the `.opencode` folders of the current folder, the projects
Settings passes (those OpenCode sessions reported) and their parents. The plugin's copies share a registry on
`globalThis`: the first copy to forward for a directory owns it until its last instance unloads, and the event ID
set is shared, so a notice reaches the pet once. Copies of releases before this one do not take part. Covered by
`providers` (both directions, folder names, foreign files, disable) and the Node plugin test (two module copies on
both plugin APIs, ownership passing on unload); Linux, Qt 6.4.2. A live OpenCode process with two installs is
not yet checked.

### Automated verification — 2026-10-14

Linux, Qt 6.11.2: the full application built successfully and all 17 CTest suites
passed, including the new OpenCode plugin test, provider subprocess/setup tests,
and all four desktop prototype shards. Uninstall script syntax was checked;
Windows installer execution remains pending.

### OpenCode 2 contract review — 2026-10-18

- [OpenCode 2 plugin documentation](https://opencode.ai/v2/docs/build/plugins/)
  and its [V1 plugin migration](https://opencode.ai/v2/docs/build/plugins/migrate-v1/)
  guide; locally installed OpenCode CLI 2.0.29.
- Payload shapes and instance behavior were captured live on this host with
  throwaway probe plugins before implementing: `session.created`/`session.deleted`
  carry the location and an optional parent ID, `session.execution.succeeded`/
  `failed`/`interrupted` replace `session.idle`/`session.error`, `permission.asked`
  exposes the tool call ID at `source.id`, questions arrive as `form.created`,
  failed tools come from the `execute.after` hook error, and one server reconciles
  a global plugin once per active location while every instance receives the
  server-wide stream (about six duplicate deliveries per event without event-ID
  deduplication).
- Live verification: the running 2.0.29 service reloaded the generated file with
  no load failure, `opencode plugin list` reports the `agent-pet` ID, and real
  sessions spawn `agent-pet hook --provider opencode --registration agent-pet-v1`
  per forwarded event.
- The OpenCode 1 path is covered by the automated synthetic test only; live
  OpenCode 1 turns were not re-run, and this host checked Linux only.

### Automated verification — 2026-10-18

Linux, Qt 6 build: `pet_events` compiles, the `opencode-plugin` CTest suite
passes, and the Node plugin test drives both the `setup(ctx)` and `server()`
paths, including event ordering, redaction, child identity, interruption
suppression, duplicate-event forwarding and dead-executable resilience.

### Antigravity contract re-review — 2026-12-19

- [Antigravity hooks](https://antigravity.google/docs/hooks): six events (SessionStart,
  PreToolUse, PostToolUse, PreInvocation, PostInvocation, Stop); no session-end,
  permission-prompt or notification event. PreToolUse `allow` continues to the
  normal permission checks and `{}` means the same; `auto_approve` is the value that
  skips a prompt. Every payload now carries `hookEventName`, `rootConversationId`
  and `cwd`. `terminationReason` is an upper-case enum (`ERROR`, `USER_CANCELED`,
  `NO_TOOL_CALL`, ...). User and workspace hooks fail open since CLI 1.5.25.
- antigravity-cli issue #1053 reports that `allow` does not bypass the permission
  gate in headless mode (CLI 1.2.7 to 1.2.9), consistent with the contract above.
- [Antigravity SDK tools](https://antigravity.google/docs/sdk/tools): built-in names
  `run_command`, `view_file`, `create_file`, `edit_file`, `search_web`,
  `read_url_content`, `invoke_subagent` (alias `start_subagent`), `ask_question`,
  and deprecated `search_directory`, `find_file`, `list_directory`.

Consequences: PreToolUse keeps the explicit `allow` (issue #145's first point does
not apply under this contract). The adapter now matches the upper-case termination
reasons (the previous lower-case comparison never matched), treats `USER_CANCELED`
as an interruption, counts a missing `invocationNum` as zero, records subagents as
children through `rootConversationId`, maps `ask_question` to waiting for input,
and classifies the newer tool names. Still unverified on a live client: whether
`invocationNum` is omitted at zero, the exact tool names in the IDE and App, and
whether hooks fire in the IDE and App at all.

### Antigravity CLI (`agy`) re-review — 2026-12-29

- [Gemini CLI to Antigravity CLI](https://developers.googleblog.com/an-important-update-transitioning-gemini-cli-to-antigravity-cli/):
  Antigravity CLI replaces Gemini CLI, which stopped serving Google AI Pro, Ultra and
  free individual users on June 18, 2026. Its [migration guide](https://antigravity.google/docs/gcli-migration)
  maps `BeforeTool`/`AfterTool` to `PreToolUse`/`PostToolUse` and moves hooks out of
  `settings.json` into a standalone `hooks.json`. So no separate Gemini CLI provider is
  added: the existing Antigravity hooks are the CLI's hooks.
- [Antigravity hooks](https://antigravity.google/docs/hooks): the CLI, app and IDE read
  `~/.gemini/config/hooks.json` (workspace `.agents/hooks.json`); the CLI ignores hooks in
  `~/.gemini/antigravity-cli/settings.json`. Events, payload fields and decisions are
  unchanged from the 2026-12-19 review. The CLI's built-in tools now include `read_file`,
  `write_file`, `manage_task` (background tasks), `define_subagent`, `send_message`,
  `list_resources`, `read_resource`, `call_mcp_tool`, `generate_image`, `schedule` and
  `browser_*`; `view_file`, `write_to_file` and `replace_file_content` are retired.
  `terminationReason` adds `MAX_INVOCATIONS`, `MAX_FORCED_INVOCATIONS`,
  `MAX_TOKEN_BUDGET_EXCEEDED`, `TERMINAL_STEP_TYPE`, `TERMINAL_CUSTOM_HOOK` and
  `INJECTED_RESPONSE`. There is still no permission, notification, quota or session-end
  event.
- Google AI developer forum reports from Antigravity and `agy` users show quota stops as
  HTTP 429 `RESOURCE_EXHAUSTED` errors.

Decision: `MAX_TOKEN_BUDGET_EXCEEDED` fails the turn with reason `limit`, and a failed
turn whose error text names a quota, rate limit, 429 or `RESOURCE_EXHAUSTED` does too
(insufficient credits or billing gives `billing`), so the pet shows out of quota as it
does for Claude and OpenCode ([ADR 0071](0071-opencode-quota-stops.md)). The text is read
in the hook for its category only and never sent. `MAX_INVOCATIONS` and the other
reasons keep finishing the turn. The new tool names map to activities (`browser_*`
browses, `manage_task` executes, `define_subagent`/`send_message` delegate,
`read_resource` reads, `list_resources` searches). A session with no workspace path is
labelled by the payload's `cwd`. Still unverified on a live `agy`: the exact wording of
its quota errors, whether a 429 that the CLI retries reaches Stop at all, and the
`agy` process name the process watch uses.
