# 0063. Seen requests calm the pet down

- Status: Accepted
- Date: 2026-12-06

## Context

A session that waits on the user (approval or input) keeps the pet in its urgent
`attention` state, with an orange badge, until the session resolves the request: the
next prompt, a tool start or end, an interruption, a stop or the end of the session.
Dismissing the bubble, opening the session or looking at its window only hid the
bubble (ADR 0007). A user who has read the question and means to answer later
still had a pet asking for them, which is the most common complaint about alerts.
Claude Code also reports one permission prompt twice (PermissionRequest, then a
Notification without the tool), so a dismissed bubble came back a few seconds later.

## Decision

Separate *seen* from *resolved*. A session in `attention` carries an `acknowledged`
flag, set when:

- the user dismisses the request's bubble (×);
- the user brings the session forward from the bubble or the session list;
- the session's window is active when the request arrives, or the user switches to it
  later. `Monitor::lookAtRequests` asks `hostActive` about once a second, only while
  an unseen request has a host window, since a backend may query the compositor over D-Bus.

A seen request stays open: it still counts in the badge and in the behavior runtime's
`attention` context, so reminders keep waiting for it as before. What changes:

- `Sessions::aggregate` reports it as `attention-seen`, a new state cue ranked below
  `thinking` and above `waiting`. Work in any session outranks it. Its default state
  is `idle` (loop), and a pet may map it to its own waiting art. It is an Activity, not
  Urgent, so surprises and celebrations may play over it.
- The badge on the pet and the tray icon is grey once every open request is seen, and
  orange while any is not. The session list shows "Needs approval · seen".
- The same request reported again (an attention event with no tool, or for a tool it
  already waits on) keeps the flag and raises no alert. An attention event for another
  tool, or any request after the old one resolved, starts unseen.

The flag lives in the session checkpoint, now version 2. Version 1 checkpoints still
restore, with their requests unseen. The wire protocol does not change.

## Consequences

The pet only shouts about requests the user has not seen yet. A user who looked and
walked away still sees the grey badge, and the request is resolved exactly as before.
Codex permission requests carry no tool, so a second Codex request while the first is
seen and unanswered is treated as a repeat. Codex blocks on one request at a time, so
this should not hide a real new one. Reminding about a seen request after a while, and
marking it seen from the session list, are possible follow-ups.

## Validation

### Linux tests — 2026-12-06

All 35 CTest suites passed on Arch Linux with Qt 6.12.1 (offscreen).
`seenRequestsCalmDownUntilANewOne` (alerts) covers seeing, ranking against other
sessions, repeats, a new tool's request and resolution. The events suite covers
checkpoint round trips, including a version 1 checkpoint. In the prototype suite,
`monitorAlertsBadgeAndQuit` covers dismissal and the repeated notification, and
`focusSessionListAndQuietHosts` covers opening a session and switching to its window.
Not yet checked on a real desktop (KWin or X11 window activation).
