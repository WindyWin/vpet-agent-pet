# 0072. Weekly and monthly recaps

- Status: Accepted
- Date: 2026-12-25

## Context

The daily recap ([0018](0018-daily-recap.md)) keeps 14 days of counters in `recap.json` but only ever shows
today. Users want to look back over a week and over a month: how much the agents did, on which projects and
days, and how that compares with the stretch before. A month needs more history than 14 days, and keeping
every day for a year would grow the file (each day may list up to 64 project folders) towards the 1 MB limit
the store reads.

## Decision

**Data.** Days stay as they are (14 kept, enough for a week and the week before). `Recap` also keeps
`RecapMonth` totals for the last 13 months: the same counters as a day summed over the calendar month (turns,
errors, approvals, long waits, turns per project up to 64), the longest run and wait, how many days had agent
work, and the busiest day with its turn count. Every counted event updates its day and its month together
(`Recap::tally`), so the months need no compaction step. `since` records the first day the months counted;
a stretch that starts before it says "Counted since …" and does not compare with the stretch before.

`recap.json` becomes version 2: `days`, `months` (`"month": "YYYY-MM"`, the counters, `active_days`, and
`busiest_day`/`busiest_turns` when there was a finished turn) and `since`. A version 1 file still loads: its
months are made from its days and `since` is its oldest day. Version 2 is validated like the days (ordered
months, whole non-negative counts, active days within the month, a busiest day inside its month and not above
its turns, `since` present whenever there are counts); an invalid file loads as empty. Still only counts,
dates and folder names.

**Periods.** `Recap::period(span, today)` builds a `RecapPeriod`:

| Span | Stretch | Made from | Compared with |
| --- | --- | --- | --- |
| Last 7 days | today and the 6 days before | kept days, with each day's turns | the 7 days before, once all of them were counted |
| This month | the 1st to today | this month's totals | last month's turns, once all of it was counted |
| Last month | the whole previous month | its totals | the month before it, likewise |

The summary is only the headline: "Last 7 days: 182 turns across 4 projects · 12 tasks done". The card reads
like a small dashboard so that it is not a wall of text: the title with the dates at its right; a row of large
figures (turns, days active such as 5/7, tasks done, and the change from the 7 days before or last month's
turns); short labelled sections (Per day with a bar for each day of the week, Projects with the 4 busiest, Tasks
done with the first 3); and one quiet line at the bottom with errors, approvals, the longest run and, for a
month, its busiest day. Colour tells the parts apart: each figure sits on a tile of its own colour (turns orange,
days green, tasks blue, the change green or red, last month purple), each section heading and project row has a
coloured mark, the busiest day's bar is darker, and errors are red. The tasks are read from the todo lists when shown (`todo::Store::finishedBetween`) and
never stored, as for the day. The day's card is unchanged.

**UI.** The menu's **Today's recap** becomes a **Recap** submenu: Today, Last 7 days, This month, Last month.
Each says its summary in the note bubble; a click shows the card. A hidden pet shows it as a tray notification
with task counts only. With Settings → Recap on, the go-home reminder adds the last 7 days on Fridays and the
month so far on the month's last weekday (Monday to Friday), and that card replaces the day's; the reminder's
own rules still apply. Dates and weekday names on the cards follow the interface language (Vietnamese dates
when the interface is Vietnamese), not only the system locale.

## Consequences

- `recap.json` holds at most 14 days and 13 months; the largest valid file stays well under 1 MB.
- Months begin counting at upgrade from whatever days version 1 kept, so the first month after the upgrade may
  be partial; the card says so.
- Older builds reject a version 2 file and start an empty recap (they read only version 1).
- Monthly totals cannot be split by week or by day beyond the 14 kept days.

## Validation

### Weekly and monthly recaps evidence — 2026-12-25

New `event-tests` cases cover the week from kept days (totals, active days, bars, busiest day, the comparison
only once the week before was counted), this month and last month from the totals (active days, busiest day,
"Counted since", the comparison only after a whole month), the 13-month window, version 1 files migrating into
months, the version 2 round trip, and invalid month data loading as empty. `prototype-tests` drive the Recap
submenu's signals, the card on a click, and the go-home reminder on a Friday, on the month's last weekday and on
another weekday. CI passed on Linux, macOS and Windows. Locally, in a cloud Ubuntu 24.04 container with Qt 6.4.2
(the 6.5 requirement lowered only in a scratch copy), `event-tests`, `todo-ui-tests` and the recap
`prototype-tests` passed, and the bubbles were captured under Xvfb in English and Vietnamese: the week's bars,
the month cards and the Recap submenu draw as intended. Still open: a real desktop session and HiDPI.
