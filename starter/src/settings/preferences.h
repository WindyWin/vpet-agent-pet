#pragma once
#include "sessions/presence.h"
#include <QDate>
#include <QPoint>
#include <QRect>
#include <QSize>
#include <QString>
#include <QStringList>
#include <QTime>
#include <QVector>

namespace pet {
struct ReminderSchedule {
    QTime lunch = QTime(12, 0);
    QTime monday = QTime(6, 0), leaveWork = QTime(16, 45), sleep = QTime(22, 0);
    bool bedtimeAt(QTime local) const {
        const QTime wake(6, 0);
        if (!sleep.isValid() || !local.isValid() || sleep == wake) return false;
        return sleep < wake ? local >= sleep && local < wake : local >= sleep || local < wake;
    }
};
struct Preferences {
    static constexpr int defaultSize = 160;
    static constexpr int minSize = 80, maxSize = 320; // Window side in pixels; the settings step is 20.
    static constexpr int recoveryMs = 15000;
    int size = defaultSize;
    QPoint position;
    bool hasPosition = false;
    bool onTop = true;
    bool muted = false; // Hides alert bubbles; the attention badge stays visible.
    bool sound = false; // Optional system beep for newly raised alerts.
    // Which alerts pop a bubble. Pet animation and badge react to everything regardless.
    enum Bubbles { RequestsOnly = 0, RequestsAndErrors = 1, AllAlerts = 2 };
    int bubbles = RequestsAndErrors;
    // How much the idle pet does on its own: fidgets, alternate idle loops and dozing off.
    enum Ambient { AmbientOff = 0, AmbientSubtle = 1, AmbientLively = 2 };
    int ambient = AmbientSubtle;
    // How sustained thinking, reading and working vary: one loop each as before, calm alternates with
    // desk continuity, or also pen spinning and small reactions. Independent of `ambient`.
    enum Activity { ActivityClassic = 0, ActivitySubtle = 1, ActivityPlayful = 2 };
    int activity = ActivityPlayful;
    // Whether agent activity sets the pet's mood: never, only cheerful, or also droopy after errors.
    enum Mood { MoodOff = 0, MoodCheerful = 1, MoodFull = 2 };
    int mood = MoodFull;
    int turns = 0; // Finished turns seen so far, for the pet's every-hundredth celebration.
    bool touch = true; // Reacts to petting, throwing and being pushed against a screen edge.
    bool todoCounter = true; // The open-task chip at the pet's feet (docs/adr/0066-todo-lists.md).
    bool todoReminders = true; // Ringing when a task is due, and the morning line about them.
    bool wander = true; // Walks, crawls and climbs along the screen after a long idle spell.
    bool easterEggs = true; // Special days, late nights and a few rare surprises.
    bool bedtimeAnimations = true; // Tired work and sleep from the configured bedtime until 06:00.
    QString birthday; // "MM-dd" for a birthday surprise, or empty.
    // Wellness reminders: minutes of active time between eye breaks, water and movement breaks; 0 is off.
    int eyeMinutes = 20, waterMinutes = 60, movementMinutes = 60;
    ReminderSchedule reminderSchedule; // Local clock times; reminders fire at most once a day.
    bool recap = true; // Adds today's recap to the go-home reminder.
    bool clockInReminder = false;
    QDate clockInHandledOn;
    // The days the clock-in reminder asks on: bit `day - 1` for each Qt::DayOfWeek (Monday is bit 0). Weekdays by default.
    static constexpr int weekdays = 0x1f, everyDay = 0x7f;
    int clockInDays = weekdays;
    // The clock-in page the reminder's Clock in button and the menu open: an http(s) address, or empty for none.
    static constexpr int maxClockInUrl = 1024;
    QString clockInUrl;
    // Interface language: "auto" (the system's), "en" or "vi". An unknown value, perhaps from a newer
    // version, reads as "auto" instead of invalidating the file.
    QString language = "auto";
    // The pet shown from the next start, by id ([a-z0-9-]{1,32}). An id this build does not know, perhaps
    // from a newer version, is kept and runs VPet meanwhile; an invalid one reads as "vpet".
    QString pet = "vpet";
    // Plugin packs to load from the next start, by id (docs/plugins.md). Ids that are not valid are dropped;
    // ones no installed pack has are kept for when it is installed.
    static constexpr int maxPlugins = 32;
    QStringList plugins;
    // Startup keys. `agent-pet autostart` edits them without a display, possibly
    // while a pet runs, so the pet re-reads them before each save.
    // Direct agent conversations: answer questions and send follow-ups from the pet. Off until chosen, since
    // it shares message text between an agent and the pet. A run can also turn it on with --interactions.
    bool agentConversations = false;
    bool hideMessagePreviews = false; // Previews show who and what kind, never the agent's words.
    bool autostart = false; // Hook launches the pet on a session start when none is running.
    IdlePolicy whenIdle = IdlePolicy::Keep;
    static QPoint visiblePosition(QPoint position, QSize size, const QVector<QRect> &screens);
    static bool validBirthday(const QString &monthDay); // "MM-dd" of a real date; February 29 counts.
    static bool validPet(const QString &id); // The rule of pet::validPetId, which this headless library cannot link.
    static bool validClockInUrl(const QString &url); // Empty, or an absolute http(s) address with a host, at most maxClockInUrl.
    static bool clockInOn(int days, QDate day) { return day.isValid() && (days >> (day.dayOfWeek() - 1)) & 1; }
};
class PreferencesStore {
public:
    explicit PreferencesStore(QString path = {});
    Preferences load();
    bool save(const Preferences &preferences);
    QString error() const { return error_; }
    QString path() const { return path_; }
private:
    QString path_, error_;
    bool writable_ = true;
};
}
