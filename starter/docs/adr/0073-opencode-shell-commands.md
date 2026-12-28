# 0073. OpenCode shell commands are classed and checked for danger in the hook

- Status: Accepted
- Date: 2026-12-27

## Context

The Claude Code, Codex and Antigravity hooks read a shell tool's command line, set `risky` for a destructive
command and class the call by what the line does ([0054](0054-command-aware-activity.md)). Only the verdict and
the class reach the pet. OpenCode's plugin sent the tool name alone, so every OpenCode `bash` call showed as plain
executing and `rm -rf` never startled the pet (issue #179). 0054 left OpenCode out because the plugin sent no
tool input at all.

The command is available inside the plugin: OpenCode 1 passes `tool.execute.before` an `output.args` object whose
`command` is the line for its `bash` tool; OpenCode 2 passes the prompt hook's `execute.before` event an `input`
whose `command` is the line for its `shell` tool (`@opencode/core` `tool/plugin/shell.ts`, read 2026-12-27).

## Decision

- For the shell tools only (`bash`, `shell`), the plugin adds the `command` string to the `tool.execute.before`
  message it writes to `agent-pet hook --provider opencode` on stdin. No other tool's input, and no other field of
  the shell tool's input (description, working directory), leaves the plugin. A message that would exceed the
  plugin's 8 KiB cap with the command is sent without it, so the tool still starts as plain shell work.
- `normalizeOpenCode` runs the same `destructiveCommand` and `commandActivity` as the other adapters and drops the
  line. The pet receives only `risky` and the activity class, exactly as for Claude Code and Codex, whose hook
  also receives the whole tool input on stdin.
- The rejected alternative was to port the classifier to the plugin's JavaScript so the line never leaves
  OpenCode. Two copies of a shell splitter would drift apart, and the hook process is already the boundary the
  other providers rely on: it runs locally, never writes the line anywhere, and sends one datagram of metadata.

## Consequences

- An OpenCode `rm -rf`, `git push --force` or `git reset --hard` startles the pet; `grep` through the shell shows
  as searching and `sed -i` as editing.
- The plugin body changes, so the 0.23 body is kept as `opencode-plugin-0.23.js` for migration on enable.
- An install that predates this keeps sending no command until `enable` (or Settings → Agents → Update) replaces it.

## Validation

### Automated evidence — 2026-12-27

Linux (Ubuntu 24.04, Qt 6.4.2 from the distribution with the version floor lowered locally for the build only):
`providers` covers both tool names, risky and non-risky lines, a tool end and a missing command, the hook
subprocess delivering `risky` and `editing` for `rm -rf` without the text, and migration of the 0.23 body. The
Node plugin test checks that only `bash`/`shell` starts carry `command`, other tools' and fields' input never leave,
and an over-long line is dropped while the start is still sent. Live OpenCode sessions, macOS and Windows remain
pending (CI runs them on the pull request).
