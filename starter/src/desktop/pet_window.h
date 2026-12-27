#pragma once
#include "animation/activity.h"
#include "animation/ambient.h"
#include "animation/easter_eggs.h"
#include "animation/mood.h"
#include "animation/player.h"
#include "animation/stage.h"
#include "desktop/touch.h"
#include "desktop/alert_bubble.h"
#include "desktop/wander.h"
#include "desktop/snooze.h"
#include "desktop/wellness.h"
#include "sessions/recap.h"
#include "settings/preferences.h"
#include <QDialog>
#include <QElapsedTimer>
#include <QMenu>
#include <QPointer>
#include <QSet>
#include <QSystemTrayIcon>
#include <QVariantAnimation>
#include <QWidget>
#include <functional>
#include <optional>

namespace pet {
namespace updates { class Controller; }
struct PackChange;
class PetWindow : public QWidget {
    Q_OBJECT
public:
    explicit PetWindow(QWidget *parent = nullptr, const QString &preferencesPath = {}, bool persist = true);
    ~PetWindow() override;
    Player &player() { return player_; }
    // The behavior runtime and how it shows on the player: every behavior's way onto the pet.
    Stage &stage() { return stage_; }
    // Tells the runtime what the window knows: whether the pet is in view and whether it is moving.
    void syncBehavior();
    Ambient &ambient() { return ambient_; }
    void setAmbientLevel(int level); // Preferences::Ambient; persisted.
    int ambientLevel() const { return int(ambient_.level()); }
    Activity &activity() { return activity_; }
    void setActivityStyle(int style); // Preferences::Activity; persisted.
    int activityStyle() const { return int(activity_.style()); }
    Mood &mood() { return mood_; }
    void setMoodLevel(int level); // Preferences::Mood; persisted.
    int moodLevel() const { return int(mood_.setting()); }
    EasterEggs &eggs() { return eggs_; }
    // Special days, late nights and rare surprises; persisted. Off, none of them happen.
    void setEasterEggsEnabled(bool enabled);
    bool easterEggsEnabled() const { return eggs_.enabled(); }
    void setBedtimeAnimations(bool enabled);
    bool bedtimeAnimations() const { return bedtimeAnimations_; }
    void setBirthday(const QString &monthDay); // "MM-dd" or empty; persisted.
    Wellness &wellness() { return wellness_; }
    // Minutes of active time between wellness reminders, from Wellness's choices; 0 is off. Persisted.
    void setEyeMinutes(int minutes);
    void setWaterMinutes(int minutes);
    void setMovementMinutes(int minutes);
    QString birthday() const { return eggs_.birthday(); }
    // Today's recap rides on the go-home reminder; persisted. The menu shows it either way.
    void setRecapEnabled(bool enabled);
    // Agent conversations (docs/interactions.md): the preference, and whether previews hide the agent's words.
    // The change is saved and announced; main starts or stops the service.
    void setAgentConversations(bool enabled);
    void setHideMessagePreviews(bool hide);
    bool agentConversations() const { return agentConversations_; }
    bool hideMessagePreviews() const { return hideMessagePreviews_; }
    bool recapEnabled() const { return recapEnabled_; }
    QString recapPath() const; // recap.json beside the preferences; empty when nothing is persisted.
    // The clock-in reminder (ADR 0059, 0065): asked once on each chosen day until it is handled.
    bool clockInReminderDue(QDate day) const {
        return clockInReminder_ && clockInHandledOn_ != day && Preferences::clockInOn(clockInDays_, day);
    }
    void finishClockInReminder(QDate day);
    void setClockInDays(int days); // Preferences::clockInDays bits; saved.
    int clockInDays() const { return clockInDays_; }
    bool setClockInUrl(const QString &url); // Saved when valid (Preferences::validClockInUrl); false otherwise.
    QString clockInUrl() const { return clockInUrl_; }
    // Opens the clock-in page in the browser and counts today's reminder as handled; false without a page, or when it
    // could not be opened (the tray or a tooltip says so).
    bool openClockInPage();
    // How a page is opened; replaced in tests.
    std::function<bool(const QUrl &)> openUrl;
    // When the pet last received an event from a provider (Sessions::lastHeard), for Settings → Agents; 0 for never.
    // Unset (preview, tests without a monitor), Settings shows no such line.
    std::function<qint64(const QString &provider)> lastHeard;
    // The project folders a provider's events named (Sessions::heardProjects); Settings checks them for a second
    // OpenCode plugin installed in a workspace. Unset, only the global install and the current folder are checked.
    std::function<QStringList(const QString &provider)> heardProjects;
    // That line: how long ago `heard` was, or, at 0, that nothing has arrived since the pet started.
    static QString heardNote(qint64 heard, qint64 now);
    void showTrayMessage(const QString &title, const QString &text); // For a hidden pet's notes.
    // Petting, throwing and hiding at a screen edge; persisted. Off, the pet only drags.
    void setTouchEnabled(bool enabled);
    bool touchEnabled() const { return touchEnabled_; }
    // What happens when the user lets go of a dragged pet moving at `velocity` (pixels per second):
    // fast enough and it falls; pushed past a screen edge while idle and it hides there.
    void letGo(QPointF velocity);
    void slideToEdge(touch::Edge edge);
    bool flying() const { return flight_.has_value(); }
    bool sliding() const { return slide_.state() == QAbstractAnimation::Running; }
    // Hiding behind a screen edge, partly off-screen. Session activity brings it back out.
    touch::Edge edge() const { return edge_; }
    bool hiding() const { return edge_ != touch::Edge::None; }
    bool dragged() const { return dragging_; } // Held by the pointer; popups wait for it to settle.
    // Walking, crawling and climbing along the screen after a long idle spell; persisted. Off, the pet
    // stays where it was put.
    void setWanderEnabled(bool enabled);
    bool wanderEnabled() const { return wanderEnabled_; }
    // While held (an open conversation or todo panel) the pet stays where it is, whatever the wander preference says.
    void setWanderHold(bool hold, const QString &holder = "conversation") {
        if (hold && wanderHolds_.isEmpty() && walking()) player_.play("idle", true); // Stops where it is.
        if (hold) wanderHolds_.insert(holder);
        else wanderHolds_.remove(holder);
    }
    // The todo counter chip at the pet's feet (docs/adr/0066-todo-lists.md): the open tasks of the current list,
    // or -1 while there are no todo lists, which also hides the menu entry. Amber when one of them is overdue
    // (red stays for sessions). Clicking it asks for the panel.
    void setTodoCount(int open, int overdue = 0, int lists = 0); // `lists`: how many have open tasks.
    int todoCount() const { return todoCount_; }
    bool todoOverdue() const { return todoLate_ > 0; }
    void setTodoReminders(bool enabled); // Ringing when tasks are due, and the morning line. Persisted.
    bool todoReminders() const { return todoReminders_; }
    void setTodoCounterShown(bool shown); // Persisted.
    bool todoCounterShown() const { return todoCounter_; }
    QRect todoChip() const; // In the window's coordinates; empty while not shown.
    // The menu entry for agent conversations exists only while the interaction service runs.
    void setConversationsAvailable(bool available);
    // Whether a move could start now: wandering is on, the mood suits it, the pet is in plain view and
    // free, it has the room the move needs, and the display server lets the app place its window.
    bool canWander(const Move &move) const;
    bool walking() const { return !walk_.isEmpty(); } // A move is playing and carries the window along.
    // The size the user chose, in screen pixels as they see them. The window itself is larger or smaller when
    // XWayland has rescaled X11 clients since the app started (see syncDisplayScale).
    void setPetSize(int pixels);
    int petSize() const { return petSize_; }
    void setClickThrough(bool enabled);
    bool clickThrough() const { return clickThrough_; }
    void recover();
    void setOnTop(bool enabled);
    // Interface language: "auto", "en" or "vi"; persisted. Applies at once: the menu, tray and open
    // bubbles relabel themselves and an open settings dialog reopens on the same page.
    void setLanguage(const QString &language);
    QString language() const { return language_; }
    // The pet shown from the next start, by id; persisted. The running pet never changes. False when the choice
    // could not be saved, in which case it is not kept.
    void migrateLegacyPet();
    bool setPet(const QString &id);
    // A choice made in Settings: saved, and recorded as waiting for a restart unless it is the running pet (restart.h).
    bool choosePet(const QString &id);
    QString pet() const { return pet_; }
    // The plugin packs loaded from the next start, by id; persisted. The running pet keeps what it loaded.
    bool setPlugins(const QStringList &ids);
    QStringList plugins() const { return plugins_; }
    // Downloads pets that are not bundled for Settings' picker; made on first use. It outlives the dialog, and a
    // completed download becomes the choice for the next start.
    void showSettings();
    void showSettingsTab(int tab); // Open the requested Settings page after a restart.
    void setUpdates(updates::Controller *controller);
    void showPreview();
    void requestQuit();
    // Quits so that main relaunches the pet; sessions and settings are already saved.
    void requestRestart();
    bool restarting() const { return restarting_; }
    // What the relaunched pet is started with: Settings on the tab it was showing, and the reasons it restarted for.
    QStringList relaunchArguments() const;
    // What the pet says once a restart has applied `reasons` (restart.h); empty for nothing to say.
    QString restartedNote(int reasons) const;
    // What Settings says is waiting for a restart; empty for nothing.
    QString pendingRestartText(int reasons) const;
    void constrainPosition();
    bool savePreferences();
    // Unresolved observed requests; independent of whether their alerts were dismissed. `unseen` of them have not been
    // seen yet: the badge is orange while any has not, and grey once every open request has been seen (ADR 0063).
    void setAttention(int sessions, int unseen);
    int attention() const { return attention_; }
    int unseenAttention() const { return unseenAttention_; }
    void setMuted(bool muted);
    bool muted() const { return muted_; }
    // Snooze (#34): alerts, sounds, reminders and remarks are silent for a while; the badge stays. In memory only.
    Snooze &snooze() { return snooze_; }
    void snoozeFor(int minutes);
    void snoozeUntilTurnEnds();
    void snoozeUntilTomorrow();
    void resumeSnooze();
    // Muted or snoozed at `now`: nothing but the attention badge shows.
    bool quiet(qint64 now) const { return muted_ || snooze_.activeAt(now); }
    // The monitor tells whether the snooze is still on, so the pet shows its "z" and the tray tooltip says so.
    void setSnoozeShown(bool snoozed);
    bool snoozeShown() const { return snoozeShown_; }
    void setSound(bool enabled);
    bool sound() const { return sound_; }
    void setBubbles(int level);
    int bubbles() const { return bubbles_; }
    bool quitting() const { return quitting_; }
    // Hidden: the window is gone but monitoring, alerts and the tray icon keep running.
    bool petHidden() const { return presence_.hidden(); }
    void setPetHidden(bool hidden); // Tray click or "Show pet"; ignored without a tray.
    void setTrayAvailable(bool available); // Detected at startup; replaceable for tests.
    Presence &presence() { return presence_; }
    void updatePresence(int sessions, qint64 now);
    // Tray tooltip and icon dot: top-level sessions, sessions needing the user, recent tool errors.
    void setStatus(int sessions, int attention, int errors);
    QString statusText() const { return tray_.toolTip(); }
    bool trayAlert() const { return trayAttention_ > 0 || trayError_; }
    void setAutostart(bool enabled);
    bool autostart() const { return autostart_; }
    void setWhenIdle(IdlePolicy policy);
    IdlePolicy whenIdle() const { return presence_.policy(); }
    QVector<QRect> screenAreas() const;
    // Global rectangle around the character itself, excluding the sprite's transparent margins.
    QRect figure() const;
    QPoint nativePos() const; // Position as the display server reports it, in Qt's logical pixels.
    // The display server counts device pixels. Qt keeps a screen's origin and divides the rest by its
    // device pixel ratio, which is not 1 under a scaled XWayland.
    static QPoint fromNative(QPoint native, QPoint screenOrigin, qreal ratio);
signals:
    void moved();
    void notificationsChanged();
    void quitRequested();
    void presenceChanged(); // The pet was hidden or shown.
    void conversationsRequested();
    void agentConversationsChanged(bool enabled);
    void hideMessagePreviewsChanged(bool hide);
    void sessionsRequested(); // A click outside the pet's touch regions, or the menu.
    void recapRequested(); // Recap → Today in the menu.
    void periodRecapRequested(pet::RecapSpan span); // Recap → Last 7 days, This month or Last month.
    void movementBreakRequested();
    void todoRequested(); // A click on the counter chip, or the menu.
protected:
    bool event(QEvent *) override;
    bool eventFilter(QObject *watched, QEvent *event) override;
    void changeEvent(QEvent *) override;
    void closeEvent(QCloseEvent *) override;
    void moveEvent(QMoveEvent *) override;
    void paintEvent(QPaintEvent *) override;
    void contextMenuEvent(QContextMenuEvent *) override;
    void mousePressEvent(QMouseEvent *) override;
    void mouseMoveEvent(QMouseEvent *) override;
    void mouseReleaseEvent(QMouseEvent *) override;
    void keyPressEvent(QKeyEvent *) override;
private:
    void packRemoved(const QString &kind, const QString &id);
    // After an import or a removal: offers to use the new pet or plugin, or to restart for a pack in use, at once.
    void offerPack(QWidget *parent, const PackChange &change);
    void pluginsChosen(); // Records whether the plugin choice differs from what this run loaded.
    void promptRestart(); // Settings closed with changes waiting: asks once whether to restart for them.
    void beginQuit(const QString &remark = {});
    void endDrag(bool released = false);
    void land();
    void slideTo(QPoint target, touch::Edge hide); // Hides at `hide` on arrival, unless it is None.
    void startWalk(const Move &move);
    void walkStep();
    void stopWalk();
    void entered(const QString &state);
    void applyPresence(Presence::Action action);
    void showAfterFlagChange(QPoint position);
    // Reads the startup keys, which `agent-pet autostart` may change while the pet runs.
    void refreshStartup();
    bool writePreferences(const std::function<void(Preferences &)> &change);
    void updateTrayIcon();
    void refreshSnoozeMenu();
    void retranslate(); // Every label set once rather than built on demand.
    void showAbout();
    void watchScreen(QScreen *screen);
    QWidget *integrationSettings(QWidget *parent);
    QWidget *conversationSettings(QWidget *parent);
    QWidget *startupSettings(QWidget *parent);
    QWidget *reminderSettings(QWidget *parent);
    updates::Controller *updates_ = nullptr;
    Player player_;
    Stage stage_;
    Ambient ambient_;
    Activity activity_;
    Mood mood_;
    EasterEggs eggs_;
    Wellness wellness_;
    Snooze snooze_;
    PreferencesStore store_;
    QMenu menu_;
    QSystemTrayIcon tray_;
    QTimer recoveryTimer_, dragTimer_, saveTimer_, flightTimer_, walkTimer_, quitTimer_;
    QVariantAnimation slide_; // Eases a let-go pet to its hiding place before the hide plays, or a climber on and off its wall.
    QPointer<QDialog> settingsDialog_, previewDialog_, aboutDialog_;
    QStringList startPlugins_; // The plugin choice this run loaded.
    int settingsTab_ = -1;     // The Settings page to reopen after a restart; -1 for none.
    int declinedRestart_ = 0;  // The reasons whose restart was put off; Settings asks again only for new ones.
    QAction *clickAction_ = nullptr, *onTopAction_ = nullptr, *muteAction_ = nullptr, *showAction_ = nullptr;
    QAction *resumeAction_ = nullptr, *turnSnoozeAction_ = nullptr, *tomorrowSnoozeAction_ = nullptr;
    QVector<QAction *> snoozeActions_; // One per Snooze::minuteChoices.
    QAction *updateAction_ = nullptr, *updatesItem_ = nullptr;
    QAction *conversationsAction_ = nullptr;
    QSet<QString> wanderHolds_;
    QAction *todoAction_ = nullptr;
    int todoCount_ = -1, todoLate_ = 0, todoLists_ = 0;
    bool todoCounter_ = true, chipPressed_ = false, todoReminders_ = true;
    QAction *clockInAction_ = nullptr;
    QMenu *recapMenu_ = nullptr;
    QAction *weekRecapAction_ = nullptr, *monthRecapAction_ = nullptr, *lastMonthRecapAction_ = nullptr;
    QAction *sessionsAction_ = nullptr, *recapAction_ = nullptr, *settingsAction_ = nullptr, *previewAction_ = nullptr;
    QAction *movementBreakAction_ = nullptr;
    QAction *recoverAction_ = nullptr, *aboutAction_ = nullptr, *quitAction_ = nullptr;
    QMenu *moreMenu_ = nullptr, *statesMenu_ = nullptr, *snoozeMenu_ = nullptr;
    void applySize();
    // Moves the window to global coordinates: QWidget::move, or a layer-shell margin under native Wayland.
    void relocate(QPoint where);
    // A layer surface moves when the compositor applies the new margin, and pointer events sent before that
    // still carry coordinates for the old place. Wait for the paint and a compositor acknowledgement.
    bool awaitingFrame_ = false, frameSyncPending_ = false;
    quint64 frameGeneration_ = 0;
    QPointer<QWindow> frames_;
    void syncDisplayScale();
    void scheduleDisplayScaleSync();
    int petSize_ = 160;
    qreal startScale_ = 0;      // XWayland's scale when Qt read it, i.e. what Qt's pixel ratio assumes; 0 where there is none.
    qreal displayFactor_ = 1;   // XWayland's scale now over startScale_.
    QString language_ = "auto";
    QString pet_ = "vpet";
    QStringList plugins_;
    int statusSessions_ = 0, statusAttention_ = 0, statusErrors_ = 0; // The tray tooltip's last counts.
    Presence presence_;
    QPixmap trayBase_;
    int trayAttention_ = 0; // Badge shown on the tray icon; -1 forces a redraw.
    bool trayError_ = false, trayUnseen_ = false;
    QPoint dragOffset_;
    bool dragStarted_ = false, petStarted_ = false;
    bool snoozeShown_ = false, fallbackDrag_ = false, dragging_ = false, clickThrough_ = false, touchEnabled_ = true, wanderEnabled_ = true, recapEnabled_ = true;
    bool agentConversations_ = false, hideMessagePreviews_ = false;
    bool bedtimeAnimations_ = true;
    bool clockInReminder_ = false;
    QDate clockInHandledOn_;
    int clockInDays_ = Preferences::weekdays;
    QString clockInUrl_;
    bool persist_ = true, ready_ = false, quitting_ = false, restarting_ = false, muted_ = false, sound_ = false, autostart_ = false;
    int attention_ = 0, unseenAttention_ = 0, bubbles_ = Preferences::RequestsAndErrors;
    QPoint pressPointer_;
    QElapsedTimer pressTimer_, flightClock_, walkClock_;
    QString pressTouch_; // What a held press pets, decided where it landed.
    QString pressTap_; // Only regions allowing a short tap; other taps open sessions.
    QString tapTouch_; // A released tap plays the touch's start, one loop, then its end.
    QVector<touch::Sample> samples_;
    touch::Patience patience_;
    QElapsedTimer touchClock_;
    NoteBubble quitNote_{this};
    std::optional<touch::Flight> flight_;
    QString walk_; // The move playing, while it carries the window.
    QPointF walkPosition_; // Where the walk has taken the window, kept to fractions of a pixel.
    touch::Edge edge_ = touch::Edge::None, slideEdge_ = touch::Edge::None;
};
}
