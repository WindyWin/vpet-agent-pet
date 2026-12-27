#include "monitor.h"
#include "i18n/language.h"
#include "ipc/session_store.h"
#include "i18n/contexts.h"
#include <QApplication>
#include <QCursor>
#include <QDateTime>
#include <QPointer>
#include <QToolTip>
#include <QUrl>
#include <algorithm>
#include <utility>

namespace pet {
// The recap's dates and weekdays follow the interface language; English keeps the system's own date format.
static QLocale recapLocale() {
    if (i18n::installed() == i18n::Language::Vietnamese) return QLocale(QLocale::Vietnamese, QLocale::Vietnam);
    return QLocale().language() == QLocale::English ? QLocale() : QLocale(QLocale::English);
}
// The last Monday to Friday of its month, when the go-home reminder sums up the month.
static bool lastWorkday(const QDate &day) {
    if (day.dayOfWeek() > Qt::Friday) return false;
    for (auto next = day.addDays(1); next.month() == day.month(); next = next.addDays(1))
        if (next.dayOfWeek() <= Qt::Friday) return false;
    return true;
}
static const QString clockInReminder = QStringLiteral("clock-in");
static bool isTodo(const QString &reminder) { return reminder.startsWith("todo:"); }
Monitor::Monitor(PetWindow &window, std::shared_ptr<hosts::FocusService> focus)
    : window_(window), focus_(std::move(focus)), recapStore_(window.recapPath()), recap_(recapStore_.load()) {
    if (focus_) {
        hostActive = [this](const Session &s) { return focus_->active(s.host, s.project); };
        bringForward = [this](const Session &s) { return focus_->focus(s.host, s.project, s.provider, s.id); };
    }
    pointer = [] { return QCursor::pos(); };
    lastPointer_ = pointer();
    processIdentity = sessionIdentity;
    // Settings → Agents says when each provider was last heard from; the window may outlive the monitor.
    window_.lastHeard = [monitor = QPointer<Monitor>(this)](const QString &provider) {
        return monitor ? monitor->sessions_.lastHeard(provider) : 0;
    };
    window_.heardProjects = [monitor = QPointer<Monitor>(this)](const QString &provider) {
        return monitor ? monitor->sessions_.heardProjects(provider) : QStringList{};
    };
    rest_.setInterval(1000);
    connect(&rest_, &QTimer::timeout, this, &Monitor::rest);
    // The clock-in reminder's Clock in button goes to the page; a click on its words only says it is done.
    connect(&note_, &NoteBubble::acted, this, [this] { acted_ = true; });
    connect(&note_, &NoteBubble::snoozed, this, &Monitor::snoozed);
    connect(&note_, &NoteBubble::clicked, this, &Monitor::answered);
    connect(&note_, &NoteBubble::later, this, &Monitor::putOff);
    connect(&note_, &NoteBubble::skipped, this, &Monitor::skipped);
    // A reminder on screen is said again in the new language; anything else was a passing remark and goes.
    connect(&note_, &NoteBubble::outdated, this, [this] {
        if (!reminder_.isEmpty()) ask(reminder_);
    });
    timer_.setInterval(250);
    connect(&timer_, &QTimer::timeout, this, [this] { update(QDateTime::currentMSecsSinceEpoch()); });
    timer_.start();
    connect(&bubble_, &AlertBubble::focusRequested, this, &Monitor::focusCurrent);
    connect(&bubble_, &AlertBubble::listRequested, this, &Monitor::toggleSessions);
    connect(&bubble_, &AlertBubble::dismissRequested, this, &Monitor::dismiss);
    connect(&list_, &SessionList::focusRequested, this, [this](const QString &key) { focusSession(key); });
    connect(&list_, &SessionList::sizeChanged, this, &Monitor::layoutBubbles);
    // A reminder keeps clear of the alert bubble and the session list, which share the pet's sides with it.
    note_.setAvoid([this] {
        QVector<QRect> taken;
        for (const QWidget *widget : {static_cast<const QWidget *>(&bubble_), static_cast<const QWidget *>(&list_)})
            if (widget->isVisible()) taken.append(widget->geometry());
        return taken;
    });
    connect(&window_, &PetWindow::moved, this, &Monitor::layoutBubbles);
    connect(&window_, &PetWindow::notificationsChanged, this, &Monitor::refreshAlerts);
    connect(&window_, &PetWindow::sessionsRequested, this, &Monitor::toggleSessions);
    connect(&window_, &PetWindow::recapRequested, this, qOverload<>(&Monitor::showRecap));
    connect(&window_, &PetWindow::periodRecapRequested, this, qOverload<RecapSpan>(&Monitor::showRecap));
    connect(&window_, &PetWindow::movementBreakRequested, this, &Monitor::startMovementBreak);
    recapTimer_.setSingleShot(true); recapTimer_.setInterval(2000);
    connect(&recapTimer_, &QTimer::timeout, this, [this] { recapStore_.save(recap_); });
    connect(&window_, &PetWindow::quitRequested, this, &Monitor::stop);
    connect(&window_.stage(), &Stage::outcome, this, &Monitor::outcome);
    connect(&window_, &PetWindow::presenceChanged, this, [this] {
        if (window_.petHidden()) { list_.hide(); note_.hide(); dropReminder(); }
        refreshAlerts();
    });
}
QString Monitor::bedtimeNote() { return Pet::tr("It's late, bro. Wrap it up and get some sleep?"); }
// Session states are cues (src/animation/cues.json): each aggregate state asks the pet to show the cue of that name.
// These are the Urgent class: they interrupt whatever the pet is doing and keep reminders and surprises away.
static bool urgent(const QString &cue) { return cue == "attention" || cue == "exhausted" || cue == "error"; }
// How long a due reminder may wait for calm before it is asked for again.
static constexpr qint64 reminderWaitMs = 10 * 60 * 1000;
static const char *const wellnessReminders[] = {"eyes", "water", "movement"};
static const char *const clockReminders[] = {"monday", "lunch", "leave-work", "sleep"};
// These ask to be confirmed: Done, Later or Skip today, and come back when ignored. Monday blues and bedtime are only said.
bool Monitor::confirmable(const QString &reminder) const {
    return reminder == "eyes" || reminder == "water" || reminder == "movement" || reminder == "lunch"
        || reminder == "leave-work" || reminder == clockInReminder || isTodo(reminder);
}
// Subagents fold into their parent, as in the running-sessions list.
static int topLevelSessions(const Sessions &sessions) {
    const auto &records = sessions.records();
    return int(std::count_if(records.begin(), records.end(), [&](const Session &s) {
        return s.parent.isEmpty() || !records.contains(s.provider + QChar(0x1f) + s.parent);
    }));
}
void Monitor::listen(std::unique_ptr<Receiver> receiver) {
    receiver->received = [this](const Event &event) { apply(event, QDateTime::currentMSecsSinceEpoch()); };
    receiver->todo = [this](const QString &command) { if (active_ && todoCommand) todoCommand(command); };
    receiver_ = std::move(receiver);
}
void Monitor::restoreSessions(const QString &path) {
    sessionPath_ = path;
    const auto now = QDateTime::currentMSecsSinceEpoch();
    if (loadSessions(path, sessions_, now)) {
        observed_ = !sessions_.records().isEmpty();
        update(now);
    }
}
bool Monitor::checkpointSessions() {
    return sessionPath_.isEmpty() || saveSessions(sessionPath_, sessions_);
}
// A custom event is a named occurrence from a script (docs/events.md). It is a reaction, not session state: it never
// reaches the sessions, the recap or the wellness timers, so it cannot change what the sessions show.
bool Monitor::apply(const Event &event, qint64 now) {
    if (active_ && event.kind == "custom") return react("custom:" + event.name, event.timestamp, now);
    if (!active_ || !sessions_.apply(event, now)) return false;
    now_ = now;
    const auto it = sessions_.records().find(event.provider + QChar(0x1f) + event.session);
    const Session *session = it == sessions_.records().end() ? nullptr : &*it;
    if (recap_.record(event, session, QDateTime::fromMSecsSinceEpoch(now).date())) recapTimer_.start();
    // Only accepted events count: duplicates and stale callbacks of an interrupted turn are dropped above.
    if (event.kind == "turn_finished" && !event.waiting) {
        window_.mood().finished(now);
        lastTurnMs_ = sessions_.records().value(event.provider + QChar(0x1f) + event.session).lastTurnMs;
    }
    else if (failure(event, session)) window_.mood().failed(now);
    // Only a prompt shows the user is there; nothing counts behind a locked screen.
    // A subagent starting is the agent's doing, not the user's: it never counts as the user being there.
    const bool subagentStart = event.kind == "prompt" && !event.parent.isEmpty();
    if (!(locked && locked())) window_.wellness().activity(now, event.kind == "prompt" && !subagentStart);
    checkpointSessions();
    if (projectSeen && !event.project.isEmpty()) projectSeen(event);
    // A snooze "until this turn finishes" ends with the last turn going on, not with whichever session finishes first.
    if (event.kind == "turn_finished" && !event.waiting) {
        const auto &records = sessions_.records();
        const bool running = std::any_of(records.begin(), records.end(), [](const Session &s) {
            return busy(s.state) || s.state == "thinking";
        });
        if (!running) window_.snooze().turnFinished();
    }
    observed_ = true; update(now);
    // A prompt opens a new turn: one getting-ready beat (a one-shot moment, not a state) before the work settles
    // in. It is a Reminder-class moment, so a destructive command's surprise and a finished turn's celebration
    // still take its place, and attention, exhausted and error, being urgent, preempt it; a session already
    // needing the user, or a hidden, mute or spoken-for pet, keeps the beat away (docs/adr/0053-turn-choreography.md).
    // A subagent's start opens no turn of its own: it gets the pet's own moment instead, one spawn clip played over the
    // work that goes on, and a pet with no art for it plays nothing (docs/adr/0064-subagent-spawn.md). Several starting
    // together share the one identity, so the clip plays once. Nothing marks a subagent's end: the clip already returned
    // to the work pose.
    if (subagentStart) window_.eggs().surprise("subagent-start", true);
    else if (event.kind == "prompt")
        window_.stage().runtime().submit(
            {"lifecycle", "turn-start", "turn-start", behavior::Policy::Reminder, behavior::Lifetime::OneShot});
    // The hook saw a destructive command start: the pet jumps, then shows the work going on. The runtime keeps
    // it away while a session waits on the user, is out of quota or just failed, or the pet is hidden.
    if (event.kind == "tool_start" && event.risky) window_.eggs().surprise("danger");
    // Work going on deep into the night earns one gentle note.
    if (event.kind == "turn_finished" && !event.waiting && !quiet() && !window_.petHidden() && window_.eggs().bedtime())
        say(bedtimeNote());
    // Background work that is still running is not a finished turn.
    if (!(event.kind == "turn_finished" && event.waiting)) react(event.kind, event.timestamp, now);
    return true;
}
// What a plugin pack says should happen now (events.json). Only an event from the last minute is worth a reaction.
// The reaction is a Surprise: it plays unless a session needs the user, the pet is held, hidden or busy with something
// bigger, and then it is let go; the trigger rests only once a reaction actually played.
bool Monitor::react(const QString &trigger, qint64 stamp, qint64 now) {
    constexpr qint64 recentMs = 60 * 1000;
    if (stamp < now - recentMs || stamp > now + recentMs) return false;
    auto &rules = window_.player().rules();
    const auto reaction = rules.pick(trigger, now, random);
    if (!reaction) return false;
    using namespace behavior;
    const auto submitted = window_.stage().runtime().submit({"plugin", trigger, "plugin-event", Policy::Surprise, Lifetime::OneShot,
                                                              0, {}, reaction->state, reaction->say});
    if (submitted != Submission::Admitted) return false;
    rules.commit(*reaction, now);
    return true;
}
// A Celebration like a finished turn's: the catalog's `todo-done` pool, else `celebrate`, or a pack's rule. The
// remark comes with it, alone for a pet with no art, and never replaces a reminder waiting for its answer.
void Monitor::todoDone(const QString &remark) { todoCelebrate("todo-done", remark); }
void Monitor::todoCleared(const QString &remark) { todoCelebrate("todo-clear", remark); }
void Monitor::todoCelebrate(const QString &trigger, const QString &remark) {
    if (!active_) return;
    const auto reaction = window_.player().rules().draw(trigger, random);
    const bool free = reminder_.isEmpty() && restLeft_ == 0 && !quiet() && !window_.petHidden();
    const auto text = reaction && !reaction->say.isEmpty() ? reaction->say : remark;
    if (!reaction || reaction->state.isEmpty()) {
        if (free && sessions_.unresolvedAttention() == 0) say(text);
        return;
    }
    using namespace behavior;
    auto &runtime = window_.stage().runtime();
    runtime.withdraw("todo", "undone");
    runtime.submit({"todo", "done", trigger, Policy::Celebration, Lifetime::OneShot, runtime.now() + EasterEggs::surpriseMs,
                    {}, reaction->state, free ? text : QString()});
}
void Monitor::todoSurprise(const QString &trigger, const QString &key) {
    if (!active_) return;
    using namespace behavior;
    auto &runtime = window_.stage().runtime();
    const auto reaction = window_.player().rules().draw(trigger, random);
    if (!reaction) return; // A pet with nothing for it leaves what is playing.
    runtime.withdraw("todo", "done"); // What was just done is taken back, or bigger news.
    const bool free = reminder_.isEmpty() && restLeft_ == 0 && !quiet() && !window_.petHidden();
    if (reaction->state.isEmpty()) {
        if (free && sessions_.unresolvedAttention() == 0 && !reaction->say.isEmpty()) say(reaction->say);
        return;
    }
    runtime.submit({"todo", key, trigger, Policy::Surprise, Lifetime::OneShot, 0, {}, reaction->state, free ? reaction->say : QString()});
}
void Monitor::todoUndone() { todoSurprise("todo-undone", "undone"); }
void Monitor::todoHeavy() { todoSurprise("todo-heavy", "heavy"); }
void Monitor::update(qint64 now) {
    if (!active_) return;
    now_ = now;
    const auto local = window_.eggs().now();
    const auto day = local.date();
    if (clockInDay_.isValid() && clockInDay_ != day) clockInAtStartup_ = false;
    if (clockInDay_ != day || !window_.clockInReminderDue(day)) {
        if (reminder_ == clockInReminder) dropReminder();
        nudges_.forget(clockInReminder);
    }
    clockInDay_ = day;
    const bool bedtime = window_.bedtimeAnimations()
        && window_.eggs().reminderSchedule().bedtimeAt(local.time());
    window_.player().setBedtime(bedtime);
    if (!bedtime) window_.stage().runtime().withdraw("bedtime", "nap");
    sessions_.expire(now);
    // A session whose agent process exited ends now rather than when it expires (Antigravity sends no session end).
    bool ended = false;
    for (const auto &key : watch_.sweep(sessions_, now, processIdentity)) ended |= sessions_.end(key);
    if (ended) checkpointSessions();
    lookAtRequests(now);
    // A reminder that faded, or was hidden, without an answer is asked again later; one that lost its bubble to
    // something else is only put off.
    if ((!reminder_.isEmpty() || restLeft_ > 0) && quiet()) {
        note_.hide(); stopRest(); released(false);
    }
    else if (!reminder_.isEmpty() && !note_.isVisible() && restLeft_ == 0) released(true);
    nudges_.settle(reminder_, now);
    window_.setSnoozeShown(window_.snooze().activeAt(now));
    // A locked screen is a break: both timers start over, nothing counts until it is unlocked, and a
    // reminder or countdown on screen goes away. The pointer is followed, so a move behind the lock does
    // not count as the user coming back.
    const bool screenLocked = locked && locked();
    if (screenLocked) {
        window_.wellness().reset(); dropReminder();
        if (pointer) lastPointer_ = pointer();
    }
    else if (pointer) {
        const auto position = pointer();
        if (position != lastPointer_) { lastPointer_ = position; window_.wellness().activity(now); }
    }
    refreshAlerts();
    if (list_.isVisible()) list_.present(sessionRows(sessions_, now));
    int errors = 0;
    for (const auto &alert : sessions_.pending()) errors += alert.kind == "error";
    window_.setStatus(topLevelSessions(sessions_), sessions_.unresolvedAttention(), errors);
    window_.updatePresence(sessions_.records().size(), now); // May hide, show or quit the pet.
    if (!active_) return;
    window_.mood().refresh(now);
    withdrawReminders(now); // Before the context and the tick, which can start waiting work.
    syncBehavior(now);
    auto &runtime = window_.stage().runtime();
    if (restKind_ == "movement" && (window_.player().held() || sessions_.unresolvedAttention() > 0 || urgent(sessions_.aggregate(now)))) {
        note_.hide(); stopRest();
    }
    runtime.tick();
    if (!screenLocked) remindClockIn();
    remind();
    remindWellness(now);
    if (!screenLocked) { remindTodos(); remindMorning(); }
    // With no sessions, allow a nighttime rest after the arrival has finished. A daytime pet keeps
    // its existing startup/ambient behavior until it has observed a session.
    if (!observed_ && (!bedtime || (runtime.showing() && runtime.showing()->policy == behavior::Policy::Startup))) return;
    using namespace behavior;
    const auto cue = sessions_.aggregate(now);
    const auto *shape = findCue(cue);
    const bool moment = shape && shape->mode == "once"; // turn-finished, error: shown once, never replayed.
    const auto submitted = runtime.submit({"session", "activity", cue, urgent(cue) ? Policy::Urgent : Policy::Activity,
                                           moment ? Lifetime::Moment : Lifetime::Persistent});
    if (bedtime && (cue == "idle" || cue == "waiting"))
        runtime.submit({"bedtime", "nap", "nap", Policy::Ambient, Lifetime::Persistent});
    // A turn that just finished is celebrated in one of several ways, or with a treat when one is due; the
    // celebration takes the turn-finished state's place.
    if (submitted != Submission::Admitted || cue != "turn-finished") return;
    if (bedtime && window_.player().hasBedtime(window_.player().stateFor("turn-finished"))) {
        // One composite acknowledgment and yawn; the normal desk exit runs before it. The runtime
        // holds it across activity changes, while urgent attention can still cut in immediately.
        // Leave earned milestone/snack rewards pending for the next daytime completion.
        runtime.submit({"bedtime", "completion", "turn-finished", Policy::Celebration, Lifetime::OneShot,
                        runtime.now() + EasterEggs::surpriseMs});
        return;
    }
    const auto celebration = window_.mood().celebrate(window_.eggs().celebration(lastTurnMs_));
    if (celebration.cue == "turn-finished") return; // No pool for any of them: the cue's own state shows.
    // A productivity snack is only a reaction; it does not confirm a water reminder for the user.
    const auto celebrated = runtime.submit({"mood", "celebration", celebration.cue, Policy::Celebration, Lifetime::OneShot,
                                            runtime.now() + EasterEggs::surpriseMs, {}, celebration.state, celebration.say});
    if (celebrated == Submission::Rejected || celebrated == Submission::Duplicate) window_.mood().keep(celebration.cue);
}
void Monitor::say(const QString &text, const QString &details, int ms) {
    stopRest();
    reminder_.clear(); // Whatever the note said before is gone.
    note_.say(text, window_.figure(), window_.screenAreas(), details, ms);
}
// Everything that decides whether a reminder would get in the way: the user is there, nothing needs them,
// nothing else is being said, and the pet is in view and free. A locked screen sees no pointer movement, so the
// user is never present behind it.
void Monitor::syncBehavior(qint64 now) {
    window_.stage().update([&](behavior::Context &c) {
        c.visible = !window_.petHidden();
        c.moving = window_.walking() || window_.sliding() || window_.flying();
        c.present = window_.wellness().present(now) && !(locked && locked());
        c.muted = window_.quiet(now);
        c.speaking = bubble_.isVisible() || note_.isVisible() || restLeft_ > 0;
        c.attention = sessions_.unresolvedAttention();
    });
}
// What the runtime did with a reminder, a treat or a rule's reaction. A reminder shows its note when it is admitted, so
// art and note come together, and a reminder that never got its turn says nothing; so does a reaction's remark.
void Monitor::outcome(const behavior::Intent &intent, behavior::Outcome outcome) {
    using behavior::Outcome;
    if (!active_) return;
    if (intent.source == "break" && restKind_ == "movement") {
        if (outcome == Outcome::Completed) {
            // Presentation is finishing a state; the next exercise starts after it has returned to idle.
            QTimer::singleShot(0, this, [this] { if (restKind_ == "movement" && restLeft_ > 0) exercise(); });
        } else if (outcome == Outcome::Interrupted || outcome == Outcome::TimedOut) {
            note_.hide(); stopRest();
        }
    }
    if (outcome == Outcome::Started && intent.effects.contains("water")) window_.wellness().given("water", now_);
    if (outcome == Outcome::Started && intent.source == "mood" && intent.cue == "birthday") window_.eggs().cheered();
    if (intent.source == "mood" && (outcome == Outcome::Dropped || outcome == Outcome::Expired)) window_.mood().keep(intent.cue);
    if (outcome != Outcome::Admitted) return;
    if (intent.source == "todo-due") { nudges_.shown(intent.key); ask(intent.key); return; }
    // A rule's remark comes with its reaction, or alone for a rule without art. Reminders take none: they say their note.
    if (!intent.remark.isEmpty() && !quiet()) say(intent.remark);
    if (intent.source == "wellness" || intent.source == "clock") {
        if (confirmable(intent.key)) { nudges_.shown(intent.key); ask(intent.key); return; }
        window_.eggs().reminded(intent.key);
        say(EasterEggs::reminderNote(intent.key, window_.eggs().now().time()));
    }
}
// A reminder that is no longer due (given, taken some other way, turned off, a break, quiet hours) stops waiting.
void Monitor::withdrawReminders(qint64 now) {
    auto &runtime = window_.stage().runtime();
    const auto clock = window_.eggs().dueReminders();
    for (const auto *reminder : clockReminders) if (!clock.contains(reminder)) { runtime.withdraw("clock", reminder); nudges_.forget(reminder); }
    auto wellness = window_.wellness().due(now); // Empty behind a locked screen: locking reset both timers.
    if (Wellness::quietAt(window_.eggs().now())) wellness.clear();
    for (const auto *reminder : wellnessReminders) if (wellness != reminder) { runtime.withdraw("wellness", reminder); nudges_.forget(reminder); }
}
// An eye break or a sip of water, once its stretch of active time is up. A due reminder waits for calm; in
// quiet hours it is let go, so the morning does not start with one.
void Monitor::remindWellness(qint64 now) {
    if (!active_) return; // The presence update may have just quit.
    auto &wellness = window_.wellness();
    auto &runtime = window_.stage().runtime();
    auto due = wellness.due(now);
    // Quiet hours and a reminder skipped for today let the interval pass without a word, so the other one can come.
    if (!due.isEmpty() && (Wellness::quietAt(window_.eggs().now()) || nudges_.skippedOn(due, window_.eggs().now().date()))) {
        wellness.given(due, now); due.clear();
    }
    if (due.isEmpty() || (locked && locked()) || nudges_.held(due, now)) return;
    using namespace behavior;
    runtime.submit({"wellness", due, due == "eyes" ? "eye-break" : due == "movement" ? "movement-break" : "water", Policy::Reminder, Lifetime::OneShot,
                    runtime.now() + reminderWaitMs});
}
// Shows a reminder as a question. The go-home reminder sums up the day, when there was agent work to sum up. The wording
// is made here so that a language change can say it again.
void Monitor::ask(const QString &reminder) {
    if (isTodo(reminder)) {
        auto title = todoRinging_.value(reminder);
        if (title.size() > 80) title = title.left(79) + QChar(0x2026);
        reminder_ = reminder;
        //: %1 = the task's title
        note_.askDue(Pet::tr("%1 is due.").arg(title), window_.figure(), window_.screenAreas(), int(Nudges::askMs));
        return;
    }
    const bool wellness = reminder == "eyes" || reminder == "water" || reminder == "movement";
    auto text = wellness ? Wellness::note(reminder) : EasterEggs::reminderNote(reminder, window_.eggs().now().time());
    if (reminder == clockInReminder) {
        text = Pet::tr("Have you clocked in today?");
        // The morning's todo line goes with the day's first question rather than in a bubble of its own.
        if (const auto line = todos.morning ? todos.morning() : QString(); !line.isEmpty()) text += "\n" + line;
    }
    QString details, card;
    if (reminder == "leave-work" && window_.recapEnabled()) {
        const auto today = recap_.day(QDate::currentDate());
        if (const auto done = tasksToday(); today.turns || !done.isEmpty()) {
            text += "\n" + Recap::summary(today, done); details = Recap::breakdown(today, done); card = Recap::breakdownHtml(today, done);
        }
        // The month's last workday sums up the month, and a Friday the week; their card takes the place of the day's.
        const auto day = window_.eggs().now().date();
        const bool monthEnd = lastWorkday(day), friday = day.dayOfWeek() == Qt::Friday;
        if (monthEnd || friday) {
            const auto period = recap_.period(monthEnd ? RecapSpan::Month : RecapSpan::Week, QDate::currentDate());
            if (const auto done = tasksIn(period); period.totals.turns || !done.isEmpty()) {
                text += "\n" + Recap::summary(period, done);
                details = Recap::breakdown(period, done, recapLocale()); card = Recap::breakdownHtml(period, done, recapLocale());
            }
        }
    }
    reminder_ = reminder;
    QString action, actionTip;
    if (reminder == "movement") action = Pet::tr("Start break");
    else if (reminder == clockInReminder && !window_.clockInUrl().isEmpty()) {
        action = Pet::tr("Clock in"); actionTip = Pet::tr("Opens %1").arg(QUrl(window_.clockInUrl()).host());
    }
    note_.ask(text, window_.figure(), window_.screenAreas(), details, int(Nudges::askMs), action, actionTip, card);
    if (reminder == clockInReminder)
        window_.stage().update([](behavior::Context &context) { context.speaking = true; });
}
// A reminder is given when it was answered, skipped, or asked as often as it will be: its interval starts over, or the
// clock reminder is done for today.
void Monitor::give(const QString &reminder) {
    nudges_.forget(reminder);
    if (isTodo(reminder)) { if (todos.letGo) todos.letGo(reminder); return; }
    if (reminder == clockInReminder && todos.morningSaid) todos.morningSaid();
    if (reminder == "eyes" || reminder == "water" || reminder == "movement") window_.wellness().given(reminder, now_);
    else if (reminder == clockInReminder) window_.finishClockInReminder(clockInDay_);
    else window_.eggs().reminded(reminder);
}
// The reminder on screen went away without an answer. Ignored ones come back, until they have been asked enough.
void Monitor::released(bool ignored) {
    const auto reminder = std::exchange(reminder_, QString());
    if (reminder.isEmpty()) return;
    if (ignored ? nudges_.ignored(reminder, now_) : (nudges_.later(reminder, now_), false)) give(reminder);
}
// A click on the reminder, or Done, means it was done: a sip or a meal earns a happy reaction at once, an eye break
// after its countdown.
void Monitor::answered() {
    if (restLeft_ > 0) { note_.hide(); stopRest(); return; } // Clicking the countdown away ends it.
    const auto reminder = std::exchange(reminder_, QString());
    const bool button = std::exchange(acted_, false);
    const bool openClockIn = button && reminder == clockInReminder;
    if (reminder.isEmpty() || !confirmable(reminder)) return;
    if (isTodo(reminder)) {
        // Only Done ticks the task: a click on the words must not finish work by accident.
        nudges_.forget(reminder);
        if (button) { if (todos.done) todos.done(reminder); return; }
        if (todos.letGo) todos.letGo(reminder);
        if (todos.open) todos.open(reminder);
        return;
    }
    give(reminder);
    if (reminder == clockInReminder && openClockIn) window_.openClockInPage();
    if (reminder == "movement") { startMovementBreak(); return; }
    if (reminder != "eyes") window_.eggs().surprise("reminder-done", true);
    if (reminder != "eyes" || !active_) return;
    restKind_ = "eyes";
    restLeft_ = Wellness::eyeRestSeconds + 1;
    rest();
    rest_.start();
}
void Monitor::putOff() { released(false); }
void Monitor::snoozed(int minutes) {
    const auto reminder = std::exchange(reminder_, QString());
    if (!isTodo(reminder)) return;
    nudges_.forget(reminder);
    if (todos.snooze) todos.snooze(reminder, minutes);
}
// Skip today: a clock reminder is given for the day anyway; a wellness one is let go until tomorrow.
void Monitor::skipped() {
    const auto reminder = std::exchange(reminder_, QString());
    if (reminder.isEmpty()) return;
    give(reminder);
    nudges_.skipDay(reminder, window_.eggs().now().date());
}
void Monitor::dropReminder() {
    if (reminder_.isEmpty() && restLeft_ == 0) return; // The note may be saying something else.
    note_.hide(); stopRest();
    released(false); // Not the user's doing: it is asked again later.
}
void Monitor::stopRest() {
    rest_.stop(); restLeft_ = 0;
    const auto kind = std::exchange(restKind_, QString());
    if (kind == "movement") window_.stage().runtime().withdraw("break", "exercise");
}
void Monitor::startMovementBreak() {
    using namespace behavior;
    auto &runtime = window_.stage().runtime();
    const Intent intent{"break", "exercise", "break-buddy", Policy::Surprise, Lifetime::OneShot};
    if (!active_ || restLeft_ > 0 || quiet() || (locked && locked()) || !runtime.admits(intent)) return;
    // Before any agent has connected, cancellation still needs an idle activity to return to.
    if (runtime.activity().isEmpty()) runtime.submit({"session", "activity", "idle", Policy::Activity, Lifetime::Persistent});
    note_.hide(); released(false);
    give("movement");
    restKind_ = "movement";
    restLeft_ = Wellness::movementRestSeconds + 1;
    rest();
    exercise();
    if (restLeft_ > 0) rest_.start();
}
void Monitor::exercise() {
    using namespace behavior;
    if (!active_ || restKind_ != "movement" || restLeft_ <= 0) return;
    if (quiet() || window_.petHidden() || (locked && locked()) || window_.player().held()) {
        note_.hide(); stopRest(); return;
    }
    const auto submitted = window_.stage().runtime().submit({"break", "exercise", "break-buddy", Policy::Surprise, Lifetime::OneShot});
    if (submitted == Submission::Rejected) { note_.hide(); stopRest(); }
}
void Monitor::rest() {
    if (locked && locked()) { dropReminder(); return; }
    if (!active_ || window_.petHidden() || --restLeft_ < 0) { stopRest(); return; }
    if (restLeft_ > 0) {
        const auto text = restKind_ == "movement" ? Pet::tr("Move with me, bro. Stretch it out…")
                                                   : Pet::tr("Eyes off the screen, bro. Look far away…");
        note_.say(text, window_.figure(), window_.screenAreas(), {}, 1500);
        return;
    }
    const bool movement = restKind_ == "movement";
    stopRest();
    if (movement) window_.wellness().given("movement", now_);
    window_.eggs().surprise("reminder-done", true);
    say(movement ? Pet::tr("That's my bro! Thanks for moving with me.") : Pet::tr("Nice, bro. Your eyes needed that."), {}, 4000);
}
void Monitor::showRecap() {
    if (!active_) return;
    const auto today = recap_.day(QDate::currentDate());
    const auto done = tasksToday();
    // A hidden pet has no bubble to speak from; the tray says it instead.
    // Notifications are kept by the desktop, so the tray gets the count of tasks and not their titles.
    if (window_.petHidden()) {
        window_.showTrayMessage(Pet::tr("Today's recap"), Recap::breakdown(today, TaskRecap{{}, done.subtasks, done.done()}));
        return;
    }
    const bool more = today.turns || !done.isEmpty();
    stopRest();
    reminder_.clear();
    note_.say(Recap::summary(today, done), window_.figure(), window_.screenAreas(), more ? Recap::breakdown(today, done) : QString(),
              NoteBubble::defaultMs, more ? Recap::breakdownHtml(today, done) : QString());
}
void Monitor::showRecap(RecapSpan span) {
    if (!active_) return;
    const auto period = recap_.period(span, QDate::currentDate());
    const auto done = tasksIn(period);
    if (window_.petHidden()) {
        window_.showTrayMessage(Recap::title(span), Recap::breakdown(period, TaskRecap{{}, done.subtasks, done.done()}, recapLocale()));
        return;
    }
    stopRest();
    reminder_.clear();
    // Even a quiet stretch has its dates and the stretch before to show.
    note_.say(Recap::summary(period, done), window_.figure(), window_.screenAreas(), Recap::breakdown(period, done, recapLocale()),
              NoteBubble::defaultMs, Recap::breakdownHtml(period, done, recapLocale()));
}
TaskRecap Monitor::tasksToday() const { return todos.doneToday ? todos.doneToday() : TaskRecap{}; }
TaskRecap Monitor::tasksIn(const RecapPeriod &period) const {
    return todos.doneBetween ? todos.doneBetween(period.from, period.to) : TaskRecap{};
}
// Due tasks ring one at a time, each a reminder of its own: it waits for calm, and one left unanswered comes back.
void Monitor::remindTodos() {
    if (!active_ || !todos.due) return;
    const auto due = todos.due();
    auto &runtime = window_.stage().runtime();
    using namespace behavior;
    QHash<QString, QString> ringing;
    for (const auto &alarm : due) ringing.insert(alarm.key, alarm.title);
    // One that was ticked, deleted or moved to another date stops asking.
    for (auto it = todoRinging_.cbegin(); it != todoRinging_.cend(); ++it) {
        if (ringing.contains(it.key())) continue;
        runtime.withdraw("todo-due", it.key());
        nudges_.forget(it.key());
        if (reminder_ == it.key()) { note_.hide(); reminder_.clear(); }
    }
    todoRinging_ = ringing;
    for (const auto &alarm : due) {
        if (nudges_.held(alarm.key, now_)) continue;
        runtime.submit({"todo-due", alarm.key, "todo-due", Policy::Reminder, Lifetime::OneShot, runtime.now() + reminderWaitMs});
        return;
    }
}
// What is due today and overdue, said at the first activity of the day. With the clock-in reminder on, it is
// part of that question instead (ask).
void Monitor::remindMorning() {
    if (!active_ || !todos.morning || !reminder_.isEmpty() || restLeft_ > 0 || quiet() || window_.petHidden()) return;
    const auto context = window_.stage().runtime().context();
    if (!context.present || context.speaking || context.attention > 0 || window_.clockInReminderDue(clockInDay_)) return;
    const auto line = todos.morning();
    if (line.isEmpty()) return;
    say(line, {}, 10000);
    if (todos.morningSaid) todos.morningSaid();
}
void Monitor::remindClockIn() {
    if (!window_.clockInReminderDue(clockInDay_) || nudges_.held(clockInReminder, now_)) return;
    using namespace behavior;
    // The monitor retries on its next tick, after checking the lock and local date again.
    Intent intent{"clock", clockInReminder, {}, Policy::Reminder};
    intent.requiresPresence = !clockInAtStartup_;
    window_.stage().runtime().submit(intent);
}
// Monday blues, lunch, the go-home nudge and bedtime: said once each day when calm, and kept for later while the pet is
// hidden or the user is away.
void Monitor::remind() {
    auto &runtime = window_.stage().runtime();
    using namespace behavior;
    // Each due reminder is submitted on its own, so one that stays blocked cannot hide an overlapping one.
    for (const auto &due : window_.eggs().dueReminders())
        if (!nudges_.held(due, now_)) runtime.submit({"clock", due, due, Policy::Reminder, Lifetime::OneShot, runtime.now() + reminderWaitMs});
}
bool Monitor::shown(const Alert &alert) const {
    if (alert.kind == "attention" && conversationQuestion && conversationQuestion(alert.session)) return false;
    const int level = window_.bubbles();
    return alert.kind == "attention" || ((alert.kind == "error" || alert.kind == "exhausted") && level >= Preferences::RequestsAndErrors) ||
           level >= Preferences::AllAlerts;
}
// Switching to the window of a session that asks for something counts as seeing the request (ADR 0063): the pet
// calms down and the badge greys, while the request stays open. Checked about once a second, and only while a
// request nobody has seen yet has a window to look at, since a backend may ask the compositor over D-Bus.
void Monitor::lookAtRequests(qint64 now) {
    if (!hostActive || sessions_.unseenAttention() == 0 || (looked_ && now >= looked_ && now - looked_ < lookIntervalMs)) return;
    looked_ = now;
    QStringList seen;
    for (auto it = sessions_.records().begin(); it != sessions_.records().end(); ++it)
        if (it->state == "attention" && !it->acknowledged && !it->host.isNull() && hostActive(*it) == platform::ActiveState::Active)
            seen << it.key();
    bool changed = false;
    for (const auto &key : seen) changed = sessions_.acknowledge(key) || changed;
    if (changed) checkpointSessions();
}
void Monitor::refreshAlerts() {
    // A new alert for the window the user is already looking at is not news.
    bool raised = false, seen = false;
    quint64 newest = heard_;
    for (const auto &alert : sessions_.pending()) {
        if (alert.serial <= heard_) continue;
        newest = std::max(newest, alert.serial);
        const auto session = sessions_.records().value(alert.session);
        if (!session.host.isNull() && hostActive && hostActive(session) == platform::ActiveState::Active) {
            // A request asked in the window the user is looking at has been seen.
            if (alert.kind == "attention") seen = sessions_.acknowledge(alert.session) || seen;
            else sessions_.dismiss(alert.session, alert.kind);
        }
        else raised = raised || shown(alert);
    }
    heard_ = newest;
    if (seen) checkpointSessions();
    window_.setAttention(sessions_.unresolvedAttention(), sessions_.unseenAttention()); // After any request was seen above.
    QVector<Alert> visible;
    for (const auto &alert : sessions_.pending()) if (shown(alert)) visible.append(alert);
    queue_.sync(visible);
    const auto *alert = queue_.current();
    if (!alert || quiet() || !active_) { bubble_.hide(); return; }
    if (raised && window_.sound()) QApplication::beep();
    // A hidden pet keeps its alerts in the tray icon and tooltip instead of a bubble.
    if (window_.petHidden()) { bubble_.hide(); return; }
    bubble_.present(describe(*alert, visible), alert->kind, queue_.more());
    bubble_.place(window_.figure(), window_.screenAreas());
    if (!bubble_.isVisible()) bubble_.show();
    layoutBubbles();
}
// Places what is showing beside the pet, most urgent first, each clear of the ones before it.
void Monitor::layoutBubbles() {
    if (window_.dragged()) return; // Re-placed once on release; chasing a fast drag made them shake and cost a round trip per move.
    const auto figure = window_.figure();
    const auto screens = window_.screenAreas();
    if (bubble_.isVisible()) bubble_.place(figure, screens);
    if (list_.isVisible()) list_.place(figure, screens, bubble_.isVisible() ? QVector<QRect>{bubble_.geometry()} : QVector<QRect>());
    if (note_.isVisible()) note_.place(figure, screens);
    emit bubblesChanged();
}
// Closing a request's bubble says the user has seen it: the request stays open, but stops being urgent.
void Monitor::dismiss() {
    const auto *alert = queue_.current();
    const QString request = alert && alert->kind == "attention" ? alert->session : QString(); // A copy: the queue re-syncs.
    queue_.dismiss(sessions_);
    if (!request.isEmpty()) sessions_.acknowledge(request);
    checkpointSessions(); refreshAlerts();
}
void Monitor::toggleSessions() {
    if (!active_) return;
    if (list_.isVisible()) { list_.hide(); return; }
    list_.present(sessionRows(sessions_, QDateTime::currentMSecsSinceEpoch()));
    list_.place(window_.figure(), window_.screenAreas(), bubble_.isVisible() ? QVector<QRect>{bubble_.geometry()} : QVector<QRect>());
    list_.show();
    layoutBubbles();
}
// Tooltip shown when Open did not raise the session's window.
static QString focusFailure(const Session &session, const hosts::FocusResult &result) {
    using platform::Outcome;
    if (session.host.isNull()) return Monitor::tr("This session started before Agent Pet could see its terminal. Its next event will fix that.");
    using hosts::Resolution;
    switch (result.resolution) {
    case Resolution::Ambiguous:
        return Monitor::tr("Several sessions in this project could be this one, so Agent Pet did not guess which pane to open.");
    case Resolution::Stale:
        return Monitor::tr("This session's pane now runs something else or has closed, so Agent Pet did not open another one in its place.");
    case Resolution::Unavailable:
        return Monitor::tr("Could not ask the terminal multiplexer which pane runs this session, so nothing was opened.");
    default: break;
    }
    QStringList text;
    if (result.activation == Outcome::Unsupported) text << Monitor::tr("This desktop session does not let Agent Pet raise windows.");
    else if (result.activation == Outcome::Skipped) text << Monitor::tr("Could not select this session's tab or pane. Check that its terminal is attached.");
    else text << Monitor::tr("Could not focus this session's window. Check that its terminal is attached.");
    return (text + result.requirements).join(' ');
}
bool Monitor::focusSession(const QString &key, const QString &parentKey) {
    const auto &records = sessions_.records();
    auto it = records.find(key);
    // A conversation's subagent thread may have no session of its own: its parent's pane shows it.
    if (it == records.end() && !parentKey.isEmpty()) it = records.find(parentKey);
    if (it == records.end()) {
        QToolTip::showText(window_.figure().center(), tr("Could not focus this session's window. Check that its terminal is attached."));
        return false;
    }
    // Copies: focusing can process events, and new hook events may change the session map.
    const QString found = it.key();
    Session session = *it;
    // A subagent runs in its parent's pane, and a multiplexer names only the root session there (herdr lists the
    // Codex session tree by its root thread), so Open asks for the top of the tree. The child's host and project
    // stand in where the root has none; a root the pet never saw is still named, so the pane can be matched.
    for (int hops = 0; hops < 8 && !session.parent.isEmpty() && session.parent != session.id; ++hops) {
        const auto up = records.find(session.provider + QChar(0x1f) + session.parent);
        if (up == records.end()) { session.id = session.parent; break; }
        const Session child = session;
        session = *up;
        if (session.host.isNull()) session.host = child.host;
        if (session.project.isEmpty()) session.project = child.project;
    }
    session.parent.clear();
    hosts::FocusResult result;
    result.activation = platform::Outcome::Unsupported;
    if (!session.host.isNull() && bringForward) result = bringForward(session);
    if (!result.raised()) {
        QToolTip::showText(window_.figure().center(), focusFailure(session, result));
        return false;
    }
    // Going there answers its bubbles and counts as seeing its request; the request keeps the badge until it resolves.
    sessions_.acknowledge(found);
    for (const auto *kind : {"attention", "exhausted", "error", "turn_finished"}) sessions_.dismiss(found, kind);
    checkpointSessions();
    refreshAlerts();
    return true;
}
void Monitor::focusCurrent() {
    if (const auto *alert = queue_.current()) focusSession(QString(alert->session)); // A copy: the queue re-syncs.
}
void Monitor::stop() {
    checkpointSessions();
    active_ = false; timer_.stop(); stopRest(); receiver_.reset(); bubble_.hide(); note_.hide(); list_.hide();
    if (recapTimer_.isActive()) { recapTimer_.stop(); recapStore_.save(recap_); }
}
}
