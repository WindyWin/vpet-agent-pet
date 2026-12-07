# 0065. Clock-in days and page

- Status: Accepted
- Date: 2026-12-07

## Context

The daily clock-in reminder ([0059](0059-daily-clock-in-reminder.md)) asked every
day, weekends included, and only asked: the user still had to find the company's
attendance page and open it. People clock in on their working days, and most do it
on a web page.

## Decision

Two optional settings in **Settings → Alerts and reminders → Clock-in**:

- **Days**: seven toggles, Monday first. The reminder is due only on a chosen
  day. Preferences store them as `clock_in_days`, a list of ISO day numbers
  (Monday 1 … Sunday 7); without the key the reminder asks Monday to Friday. An
  empty list asks on no day; a number outside 1–7 makes the file invalid, as
  for every other key.
- **Page**: an `http` or `https` address with a host, at most 1,024 characters,
  stored as `clock_in_url`. An address typed without a scheme gets one
  (`QUrl::fromUserInput`); anything else, such as `file:` or `javascript:`, is
  refused inline and never saved.

With a page, the reminder's Done button reads **Clock in**; its tooltip names the
page's host. Pressing it opens the page in the default browser and answers the
reminder for today, like Done. A click on the reminder's words stays a plain Done
and opens nothing, so a stray click never launches a browser. **Open clock-in
page** in the pet's menu, shown only while a page is set, opens it at any time and
also counts as today's clock-in when the reminder was still due. When the page
cannot be opened, the tray (or a tooltip) says so and the reminder is not
answered from the menu.

`NoteBubble::ask` takes the action's tooltip; with one, the action belongs to the
button alone, which emits `acted` before `clicked`. The movement break keeps its
old behavior, where the words start the break too. `PetWindow::openUrl` is the
opener, replaced in tests.

## Consequences

Users who already had the reminder on stop getting it on Saturday and Sunday
until they tick those days. The page is opened by the system's URL handler; Agent
Pet never fetches it and does not know whether the user actually clocked in.
Opening the page counts as clocking in.

## Validation

### Linux tests — 2026-12-07

`clockInDaysAndPage` and the updated `dailyClockInReminder` passed with Qt
offscreen: day toggles enable with the reminder and save as ISO numbers; a
Saturday asks only once ticked; a weekend is skipped by default and Monday asks;
an `ftp:` page is refused with the inline error and not saved; a bare host gets
`http://`; **Clock in** opens the page through the replaceable opener and saves
today as handled; a click on the words opens nothing; the menu action opens the
page, fails without a page or when the opener fails; `javascript:` is refused; a
day number of 0 invalidates the file.
