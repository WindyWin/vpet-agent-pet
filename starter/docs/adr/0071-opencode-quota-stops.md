# 0071. OpenCode rate limits and exhausted credits show as out of quota

- Status: Accepted
- Date: 2026-12-23

## Context

Claude Code's `StopFailure` names its error type, so a rate limit or exhausted credits put the pet in the
`exhausted` state with the reason `limit` or `billing` ([events](../events.md)). The OpenCode bridge sent every
failure as a plain failed turn: the pet reacted with **Turn failed** for a moment and then rested, even while
OpenCode was waiting minutes for a rate limit to clear.

OpenCode 2.0.29 (`@opencode/core`, `@opencode/schema`, `@opencode/ai` 2.0.29, read 2026-12-23) reports a failure as
`Session.StructuredError` `{ type, message, status?, response? }`. `toSessionError` maps the provider's classified
error to `provider.rate-limit` (`RateLimit`), `provider.quota` (`QuotaExceeded`: insufficient quota, billing error,
credit and usage caps, including OpenCode Zen's 429/402 account caps), `provider.auth`, `provider.transport` and
others. A rate limit is retryable: OpenCode retries up to ten times with exponential backoff, waiting at least what
the provider's `Retry-After` asks, up to 15 minutes a try, and publishes `session.retry.scheduled`
`{ sessionID, attempt, at, error }` before each wait. Only when retries run out does `session.execution.failed`
carry the error. A quota error is not retried. OpenCode 1 sends `session.error` with an `APIError` whose data has
the HTTP `statusCode`.

## Decision

- The plugin maps `provider.rate-limit` to `limit` and `provider.quota` to `billing`; OpenCode 1's `APIError`
  maps by status, 429 to `limit` and 402 to `billing`. It forwards only that reason with the failure, never the
  error's type, message, status or body. `provider.auth` and everything else stay plain failures.
- A scheduled retry for a quota error whose wait (`at` minus the event's `created`) is 30 seconds or more is shown
  as a quota stop right away, without marking the turn failed, so a retry that succeeds still finishes the turn.
  Shorter waits (the usual backoff of up to 10 seconds) pass without a signal. The plugin reports a stop once per
  session and reason until a prompt, a tool start, a finish or the session's end, so repeated retries and the final
  failure of the same kind do not raise the alert again.
- The adapter copies the reason onto `turn_failed` only when it is `limit` or `billing`. The protocol, the
  session state machine and the alerts are unchanged.
- The previous released plugin body (0.18.0 to 0.22.x) is kept as `opencode-plugin-0.18.js` and accepted byte for
  byte, so `enable` replaces an unmodified install in place, as for the V1 body.

## Consequences

OpenCode users see **Usage limit reached** or **Out of credits** for the same causes as Claude Code users, and see a
long rate-limit wait while it happens instead of a thinking pet. A rate limit that clears within a few short retries
shows nothing, as in Claude Code. OpenCode 1 cannot tell an exhausted OpenAI quota (429 `insufficient_quota`) from a
rate limit by status alone, so it shows as a usage limit. An existing install keeps the old plugin, and its plain
failures, until `enable` runs again.

## Validation

### Contract and unit tests — 2026-12-23

The event and error shapes above were read from the published OpenCode 2.0.29 packages and the `@opencode-ai/sdk`
1.19.6 types. `opencode-plugin` covers the V1 status mapping, the V2 failure mapping, short and long retries, one
report per stop, a retry that succeeds, a new stop after work resumed, non-quota errors and redaction; `providers`
covers the adapter's reason filter, the resulting `exhausted` session, and `enable` replacing the 0.18 and V1
bodies. Written in a cloud container without Qt; the Node suite ran there, the Qt suites run in CI. Not yet seen
against a live OpenCode 2.0.29 server hitting a real rate limit or quota error.
