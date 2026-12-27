#include "providers/registry.h"
#include "updates/controller.h"
#include "pet_window.h"
#include "pack_controls.h"
#include "pack_preview.h"
#include "settings_layout.h"
#include "animation/pet_library.h"
#include "desktop/pet_picker.h"
#include "desktop/restart.h"
#include "desktop/plugin_list.h"
#include "platform/contracts/native_window.h"
#include "desktop/overlay.h"
#include "ipc/autostart.h"
#include "providers/integrations.h"
#include "i18n/contexts.h"
#include "i18n/language.h"
#include "version.h"
#include <QApplication>
#include <QCheckBox>
#include <QCloseEvent>
#include <QComboBox>
#include <QContextMenuEvent>
#include <QDateEdit>
#include <QTimeEdit>
#include <QDialogButtonBox>
#include <QDesktopServices>
#include <QDir>
#include <QUrl>
#include <QFile>
#include <QFileInfo>
#include <QFormLayout>
#include <QFrame>
#include <QGroupBox>
#include <QJsonObject>
#include <QKeyEvent>
#include <QMessageBox>
#include <QLabel>
#include <QLineEdit>
#include <QMouseEvent>
#include <QPainter>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QScreen>
#include <QSignalBlocker>
#include <QShortcut>
#include <QSpinBox>
#include <QStandardItemModel>
#include <QScrollBar>
#include <QTextBrowser>
#include <QToolTip>
#include <QHelpEvent>
#include <QHBoxLayout>
#include <QVBoxLayout>
#include <QWindow>
#include <QtMath>

namespace pet {
// Qt has no Vietnamese catalog for its standard buttons, so the button is labeled here.
static void warn(QWidget *parent, const QString &title, const QString &text) {
    QMessageBox box(QMessageBox::Warning, title, text, QMessageBox::NoButton, parent);
    box.addButton(PetWindow::tr("OK"), QMessageBox::AcceptRole); box.exec();
}
// Dialogs are built in one go, so a language change rebuilds them rather than relabeling them, at the same place.
// The old one is closed and deleted later: this may run inside one of its own signals. `open` builds the new one,
// or returns null when it should not come back.
static void rebuild(QPointer<QDialog> &slot, QObject *context, std::function<QDialog *()> open) {
    auto *dialog = slot.data(); if (!dialog) return;
    const auto position = dialog->pos();
    slot.clear(); dialog->close();
    QTimer::singleShot(0, context, [open = std::move(open), position] { if (auto *fresh = open()) fresh->move(position); });
}
// The persistent attention badge, drawn on the pet and on the tray icon: orange while a request is unseen, grey once
// every open request has been seen.
static QColor attentionColor(bool unseen) { return unseen ? QColor("#d9480f") : QColor("#868e96"); }
static void drawBadge(QPainter &painter, const QRect &badge, const QColor &color, const QString &text) {
    painter.save();
    painter.setRenderHint(QPainter::Antialiasing);
    painter.setPen(QPen(Qt::white, 2)); painter.setBrush(color);
    painter.drawEllipse(badge);
    auto font = painter.font(); font.setBold(true); font.setPixelSize(badge.height() * 3 / 5); painter.setFont(font);
    painter.drawText(badge, Qt::AlignCenter, text);
    painter.restore();
}
// Hiding behind a screen edge is a rest: it lasts while the pet idles, and session activity ends it.
static behavior::Intent edgeIntent(const QString &state) {
    return {"touch", "edge", state, behavior::Policy::Ambient, behavior::Lifetime::Persistent};
}
// A checklist mark and the number of open tasks; the mark alone with nothing open. Amber with one overdue.
static void drawTodoChip(QPainter &painter, const QRect &chip, int open, bool overdue) {
    painter.save();
    painter.setRenderHint(QPainter::Antialiasing);
    const qreal h = chip.height();
    painter.setPen(QPen(QColor("#453324"), 1.4)); painter.setBrush(QColor(overdue ? "#ffc94d" : "#fff7e3"));
    painter.drawRoundedRect(QRectF(chip).adjusted(1, 1, -1, -1), h / 3, h / 3);
    const QRectF icon(chip.left() + h * 0.28, chip.top() + h * 0.26, h * 0.6, h * 0.48);
    painter.setPen(QPen(QColor("#453324"), qMax(1.2, h / 14), Qt::SolidLine, Qt::RoundCap));
    for (int row = 0; row < 3; ++row) {
        const qreal y = icon.top() + row * icon.height() / 2;
        painter.drawPoint(QPointF(icon.left(), y));
        painter.drawLine(QPointF(icon.left() + icon.width() * 0.34, y), QPointF(icon.right(), y));
    }
    if (open > 0) {
        QFont font = painter.font(); font.setBold(true); font.setPixelSize(qMax(10, int(h * 0.62)));
        painter.setFont(font);
        painter.drawText(QRectF(icon.right(), chip.top(), chip.right() - icon.right(), h), Qt::AlignCenter,
                         open > 99 ? QString("99+") : QString::number(open));
    }
    painter.restore();
}
PetWindow::PetWindow(QWidget *parent, const QString &path, bool persist)
    : QWidget(parent), player_(this), stage_(player_, [this] { return eggs_.now().toMSecsSinceEpoch(); }, this),
      ambient_(player_, this), activity_(player_, this), mood_(player_, this), eggs_(player_, this), store_(path), menu_(this), tray_(this), persist_(persist) {
    setAcceptDrops(true); installEventFilter(this);
    const auto preferences = persist_ ? store_.load() : Preferences{};
    setWindowTitle("Agent Pet");
    setWindowFlags(Qt::Tool | Qt::FramelessWindowHint);
    setWindowFlag(Qt::WindowStaysOnTopHint, preferences.onTop);
    setAttribute(Qt::WA_TranslucentBackground);
    setAttribute(Qt::WA_MacAlwaysShowToolWindow); // macOS otherwise hides tool windows while another app is active.
    setAccessibleName("Agent Pet");
    startScale_ = platform::nativeDisplayScale().value_or(0);
    setPetSize(preferences.size);
    muted_ = preferences.muted; sound_ = preferences.sound; bubbles_ = qBound(0, preferences.bubbles, 2);
    ambient_.setLevel(AmbientLevel(qBound(0, preferences.ambient, 2)));
    activity_.setStyle(ActivityStyle(qBound(0, preferences.activity, 2)));
    mood_.setSetting(MoodSetting(qBound(0, preferences.mood, 2))); mood_.setTurns(preferences.turns);
    connect(&mood_, &Mood::counted, this, [this] { if (ready_) saveTimer_.start(); });
    touchEnabled_ = preferences.touch; wanderEnabled_ = preferences.wander; todoCounter_ = preferences.todoCounter; todoReminders_ = preferences.todoReminders; recapEnabled_ = preferences.recap;
    clockInReminder_ = preferences.clockInReminder; clockInHandledOn_ = preferences.clockInHandledOn;
    clockInDays_ = preferences.clockInDays & Preferences::everyDay; clockInUrl_ = preferences.clockInUrl;
    openUrl = [](const QUrl &url) { return QDesktopServices::openUrl(url); };
    agentConversations_ = preferences.agentConversations; hideMessagePreviews_ = preferences.hideMessagePreviews;
    ambient_.setMoveGate([this](const Move &move) { return canWander(move); });
    eggs_.setReminderSchedule(preferences.reminderSchedule);
    eggs_.setEnabled(preferences.easterEggs); eggs_.setBirthday(preferences.birthday);
    bedtimeAnimations_ = preferences.bedtimeAnimations;
    wellness_.setEyeMinutes(preferences.eyeMinutes); wellness_.setWaterMinutes(preferences.waterMinutes);
    wellness_.setMovementMinutes(preferences.movementMinutes);
    ambient_.setEasterEggs(&eggs_);
    ambient_.setStage(&stage_); eggs_.setStage(&stage_);
    connect(&player_, &Player::entered, this, &PetWindow::entered);
    autostart_ = preferences.autostart; presence_.setPolicy(preferences.whenIdle);
    language_ = preferences.language;
    pet_ = preferences.pet;
    plugins_ = preferences.plugins; startPlugins_ = plugins_;
    setPackChangeHandler(this, [this](QWidget *parent, const PackChange &change) { offerPack(parent, change); });
    connect(&player_, &Player::changed, this, qOverload<>(&PetWindow::update));
    connect(&player_, &Player::looped, this, [this](const QString &state) {
        if (tapTouch_.isEmpty() || state != tapTouch_) return;
        tapTouch_.clear();
        player_.release();
    });
    // Shutdown always ends: its animation finished, failed or ran out of time, or nobody could see it.
    connect(&stage_, &Stage::finished, this, [] { qApp->quit(); });
    // Monitoring stops when quitting starts, so this keeps the runtime's clock going for the shutdown's bound.
    quitTimer_.setInterval(250);
    connect(&quitTimer_, &QTimer::timeout, this, [this] { stage_.runtime().tick(); });
    touchClock_.start();
    // Everyday actions stay at the top level; previews, troubleshooting, updates and credits go under More.
    // retranslate() labels them.
    showAction_ = menu_.addAction(QString());
    showAction_->setCheckable(true); showAction_->setChecked(true);
    connect(showAction_, &QAction::toggled, this, [this](bool shown) { setPetHidden(!shown); });
    menu_.addSeparator();
    sessionsAction_ = menu_.addAction(QString(), this, &PetWindow::sessionsRequested);
    todoAction_ = menu_.addAction(QString(), this, &PetWindow::todoRequested); todoAction_->setVisible(false);
    conversationsAction_ = menu_.addAction(QString(), this, &PetWindow::conversationsRequested);
    conversationsAction_->setVisible(false);
    // Today, the last seven days and the months each have their recap.
    recapMenu_ = menu_.addMenu(QString());
    recapAction_ = recapMenu_->addAction(QString(), this, &PetWindow::recapRequested);
    weekRecapAction_ = recapMenu_->addAction(QString(), this, [this] { emit periodRecapRequested(RecapSpan::Week); });
    monthRecapAction_ = recapMenu_->addAction(QString(), this, [this] { emit periodRecapRequested(RecapSpan::Month); });
    lastMonthRecapAction_ = recapMenu_->addAction(QString(), this, [this] { emit periodRecapRequested(RecapSpan::LastMonth); });
    clockInAction_ = menu_.addAction(QString(), this, &PetWindow::openClockInPage);
    clockInAction_->setVisible(!clockInUrl_.isEmpty());
    movementBreakAction_ = menu_.addAction(QString(), this, &PetWindow::movementBreakRequested);
    connect(&menu_, &QMenu::aboutToShow, this, [this] {
        using namespace behavior;
        movementBreakAction_->setEnabled(!quiet(QDateTime::currentMSecsSinceEpoch())
            && stage_.runtime().admits({"break", "exercise", "break-buddy", Policy::Surprise, Lifetime::OneShot}));
    });
    muteAction_ = menu_.addAction(QString());
    muteAction_->setCheckable(true); muteAction_->setChecked(muted_);
    connect(muteAction_, &QAction::toggled, this, &PetWindow::setMuted);
    snoozeMenu_ = menu_.addMenu(QString());
    for (const int minutes : Snooze::minuteChoices) {
        snoozeActions_.append(snoozeMenu_->addAction(QString(), this, [this, minutes] { snoozeFor(minutes); }));
        snoozeActions_.last()->setData(minutes);
    }
    turnSnoozeAction_ = snoozeMenu_->addAction(QString(), this, &PetWindow::snoozeUntilTurnEnds);
    tomorrowSnoozeAction_ = snoozeMenu_->addAction(QString(), this, &PetWindow::snoozeUntilTomorrow);
    snoozeMenu_->addSeparator();
    resumeAction_ = snoozeMenu_->addAction(QString(), this, &PetWindow::resumeSnooze);
    // The remaining time is worded when the menu opens, and Resume only shows while there is something to resume.
    connect(snoozeMenu_, &QMenu::aboutToShow, this, &PetWindow::refreshSnoozeMenu);
    onTopAction_ = menu_.addAction(QString());
    onTopAction_->setCheckable(true); onTopAction_->setChecked(preferences.onTop);
    connect(onTopAction_, &QAction::toggled, this, &PetWindow::setOnTop);
    menu_.addSeparator();
    updateAction_ = menu_.addAction(QString()); updateAction_->setVisible(false); // Only while an update waits.
    settingsAction_ = menu_.addAction(QString(), this, &PetWindow::showSettings);
    auto *more = moreMenu_ = menu_.addMenu(QString());
    statesMenu_ = more->addMenu(QString());
    for (const auto &state : player_.states()) // Catalog names, for developers.
        statesMenu_->addAction(state, this, [this, state] { if (!quitting_) player_.select(state); });
    previewAction_ = more->addAction(QString(), this, &PetWindow::showPreview);
    more->addSeparator();
    clickAction_ = more->addAction(QString());
    clickAction_->setCheckable(true);
    connect(clickAction_, &QAction::toggled, this, &PetWindow::setClickThrough);
    recoverAction_ = more->addAction(QString(), this, &PetWindow::recover);
    more->addSeparator();
    updatesItem_ = more->addAction(QString()); updatesItem_->setVisible(false);
    // Connected once; they open whichever controller setUpdates() handed over last.
    const auto openUpdates = [this] { if (updates_) updates_->showSettings(this); };
    connect(updatesItem_, &QAction::triggered, this, openUpdates);
    connect(updateAction_, &QAction::triggered, this, openUpdates);
    aboutAction_ = more->addAction(QString(), this, &PetWindow::showAbout);
    menu_.addSeparator();
    quitAction_ = menu_.addAction(QString(), this, &PetWindow::requestQuit);
    trayBase_ = player_.pixmap();
    updateTrayIcon();
    tray_.setContextMenu(&menu_);
    connect(&tray_, &QSystemTrayIcon::activated, this, [this](auto reason) {
        if (reason != QSystemTrayIcon::Trigger) return;
        if (presence_.canHide()) setPetHidden(!petHidden());
        else recover();
    });
    setTrayAvailable(QSystemTrayIcon::isSystemTrayAvailable());
    retranslate();
    recoveryTimer_.setSingleShot(true);
    connect(&recoveryTimer_, &QTimer::timeout, this, [this] { setClickThrough(false); });
    dragTimer_.setInterval(40);
    connect(&dragTimer_, &QTimer::timeout, this, [this] {
        const auto native = platform::nativeLeftButtonDown();
        const auto position = nativePos();
        samples_.append({pressTimer_.elapsed(), position}); // The last ones tell how fast it was let go.
        if (samples_.size() > 16) samples_.removeFirst();
        if (!(native.has_value() ? *native : bool(QApplication::mouseButtons() & Qt::LeftButton))) endDrag(true);
        // Held still past a click, a press pets whatever it landed on until let go.
        else if (!dragStarted_ && !player_.held() && !pressTouch_.isEmpty() && pressTimer_.elapsed() >= touch::holdMs) {
            petStarted_ = true;
            player_.hold(pressTouch_);
        }
        if (patience_.petting(touchEnabled_ && dragging_ && player_.held()
                             && !pressTouch_.isEmpty() && player_.state() == pressTouch_, touchClock_.elapsed()))
            beginQuit(Pet::tr("Easy, bro! Too much petting. I need a break. Bye!"));
        if (patience_.dragging(touchEnabled_ && dragging_ && player_.isDragging(), touchClock_.elapsed()))
            beginQuit(Pet::tr("Put me down, bro! I'm out!"));
    });
    flightTimer_.setInterval(16);
    flightTimer_.setTimerType(Qt::PreciseTimer);
    connect(&flightTimer_, &QTimer::timeout, this, [this] {
        if (!flight_) { flightTimer_.stop(); return; }
        const bool airborne = flight_->step(flightClock_.restart());
        relocate(flight_->position());
        if (!airborne) land();
    });
    walkTimer_.setInterval(33);
    connect(&walkTimer_, &QTimer::timeout, this, &PetWindow::walkStep);
    slide_.setDuration(280); slide_.setEasingCurve(QEasingCurve::OutCubic);
    connect(&slide_, &QVariantAnimation::valueChanged, this, [this](const QVariant &value) { relocate(value.toPoint()); });
    connect(&slide_, &QVariantAnimation::finished, this, [this] {
        // Arrived: it hides there as a rest, which the runtime allows only while nothing else is going on.
        const auto &touch = player_.touch();
        syncBehavior();
        if (dragging_ || quitting_ || flight_) return;
        const auto hide = slideEdge_ == touch::Edge::Left ? touch.edgeLeft : slideEdge_ == touch::Edge::Right ? touch.edgeRight : QString();
        if (!hide.isEmpty()) stage_.runtime().submit(edgeIntent(hide));
    });
    saveTimer_.setSingleShot(true); saveTimer_.setInterval(250);
    connect(&saveTimer_, &QTimer::timeout, this, &PetWindow::savePreferences);
    new QShortcut(QKeySequence(Qt::Key_Escape), this, [this] { requestQuit(); });
    new QShortcut(QKeySequence(Qt::Key_Space), this, [this] {
        if (!quitting_) player_.play(player_.state() == player_.stateFor("idle") ? "thinking" : "idle");
    });
    new QShortcut(QKeySequence(Qt::Key_Menu), this, [this] { menu_.popup(mapToGlobal(rect().center())); });
    new QShortcut(QKeySequence("Ctrl+,"), this, [this] { showSettings(); });
    for (auto *screen : QApplication::screens()) watchScreen(screen);
    connect(qApp, &QGuiApplication::screenAdded, this, [this](QScreen *screen) {
        watchScreen(screen); constrainPosition(); scheduleDisplayScaleSync();
    });
    connect(qApp, &QGuiApplication::screenRemoved, this, [this] {
        QTimer::singleShot(0, this, &PetWindow::constrainPosition); scheduleDisplayScaleSync();
    });
    overlay::prepare(this, preferences.onTop, true); // After the size: a layer surface is created at the window's size.
    relocate(preferences.hasPosition ? preferences.position : QPoint(-1000000, -1000000));
    constrainPosition();
    ready_ = true;
    stage_.runtime().submit({"lifecycle", "start", "start", behavior::Policy::Startup});
}
PetWindow::~PetWindow() { savePreferences(); }
void PetWindow::changeEvent(QEvent *event) {
    if (event->type() == QEvent::LanguageChange) retranslate();
    QWidget::changeEvent(event);
}
void PetWindow::refreshSnoozeMenu() {
    const auto now = QDateTime::currentMSecsSinceEpoch();
    const bool snoozed = snooze_.activeAt(now);
    snoozeMenu_->setTitle(snoozed ? tr("Snoozed") : tr("Snooze"));
    for (auto *action : snoozeActions_)
        action->setText(action->data().toInt() == 60 ? tr("For 1 hour") : tr("For %1 minutes").arg(action->data().toInt()));
    turnSnoozeAction_->setText(tr("Until this turn finishes"));
    tomorrowSnoozeAction_->setText(tr("Until tomorrow"));
    resumeAction_->setVisible(snoozed);
    const auto left = int((snooze_.remaining(now) + 59999) / 60000);
    //: %1 = minutes left of a snooze
    resumeAction_->setText(left > 0 ? tr("Resume now (%1 min left)").arg(left) : tr("Resume now"));
}
void PetWindow::retranslate() {
    movementBreakAction_->setText(tr("Take a movement break"));
    setToolTip(tr("Click for running sessions · Hold still to pet · Drag to move, or throw · Push past a screen edge to hide\n"
                  "Right-click for controls · Esc to quit"));
    showAction_->setText(tr("Show pet"));
    showAction_->setToolTip(showAction_->isEnabled() ? QString() : tr("Hiding needs a system tray to show the pet again"));
    sessionsAction_->setText(tr("Running sessions…"));
    todoAction_->setText(tr("Todo"));
    conversationsAction_->setText(tr("Agent conversations (Beta)…"));
    recapMenu_->setTitle(tr("Recap"));
    recapAction_->setText(tr("Today"));
    weekRecapAction_->setText(tr("Last 7 days"));
    monthRecapAction_->setText(tr("This month"));
    lastMonthRecapAction_->setText(tr("Last month"));
    clockInAction_->setText(tr("Open clock-in page"));
    muteAction_->setText(tr("Mute alerts"));
    refreshSnoozeMenu();
    onTopAction_->setText(tr("Always on top"));
    settingsAction_->setText(tr("Settings…"));
    moreMenu_->setTitle(tr("More"));
    statesMenu_->setTitle(tr("Preview state"));
    previewAction_->setText(tr("Animation preview…"));
    clickAction_->setText(tr("Click-through for 15 seconds"));
    recoverAction_->setText(tr("Recover pet position and input"));
    updatesItem_->setText(tr("Updates…"));
    if (updates_) updateAction_->setText(updates_->indicator());
    aboutAction_->setText(tr("About and artwork terms…"));
    quitAction_->setText(tr("Quit"));
    setAccessibleDescription(attention_ == 1 ? tr("1 session waiting for you")
                             : attention_ > 1 ? tr("%1 sessions waiting for you").arg(attention_) : QString());
    setStatus(statusSessions_, statusAttention_, statusErrors_);
    if (settingsDialog_) {
        const auto *navigation = settingsDialog_->findChild<QListWidget *>("settingsNavigation");
        const int page = navigation->currentRow();
        const auto dialogSize = settingsDialog_->size();
        const auto *focused = settingsDialog_->focusWidget();
        const auto focusName = focused ? focused->objectName() : QString();
        int scrollPosition = 0;
        for (auto *scroll : settingsDialog_->findChildren<QScrollArea *>("settingsPageScroll"))
            if (scroll->isVisible()) scrollPosition = scroll->verticalScrollBar()->value();
        rebuild(settingsDialog_, this, [this, page, dialogSize, focusName, scrollPosition]() -> QDialog * {
            if (quitting_) return nullptr;
            showSettingsTab(page);
            settingsDialog_->resize(dialogSize);
            if (!focusName.isEmpty())
                if (auto *widget = settingsDialog_->findChild<QWidget *>(focusName); widget && widget->isVisible())
                    widget->setFocus();
            for (auto *scroll : settingsDialog_->findChildren<QScrollArea *>("settingsPageScroll"))
                if (scroll->isVisible()) scroll->verticalScrollBar()->setValue(scrollPosition);
            return settingsDialog_;
        });
    }
    rebuild(previewDialog_, this, [this]() -> QDialog * { if (quitting_) return nullptr; showPreview(); return previewDialog_; });
    rebuild(aboutDialog_, this, [this]() -> QDialog * { if (quitting_) return nullptr; showAbout(); return aboutDialog_; });
    if (updates_) updates_->retranslate(this);
}
void PetWindow::setLanguage(const QString &language) {
    language_ = language == "en" || language == "vi" ? language : "auto";
    writePreferences([this](Preferences &preferences) { preferences.language = language_; });
    i18n::install(i18n::fromName(language_));
}
void PetWindow::setTodoCount(int open, int overdue, int lists) {
    open = qMax(-1, open);
    todoAction_->setVisible(open >= 0);
    todoLists_ = lists; // Only the tooltip says it.
    if (open == todoCount_ && overdue == todoLate_) return;
    todoCount_ = open; todoLate_ = overdue;
    update();
}
void PetWindow::setTodoReminders(bool enabled) {
    if (enabled == todoReminders_) return;
    todoReminders_ = enabled;
    if (ready_) saveTimer_.start();
}
void PetWindow::setTodoCounterShown(bool shown) {
    if (shown == todoCounter_) return;
    todoCounter_ = shown;
    if (ready_) saveTimer_.start();
    update();
}
// Left of the feet: the sprite's figure is the middle half of the window.
QRect PetWindow::todoChip() const {
    if (todoCount_ < 0 || !todoCounter_) return {};
    const int h = qMax(18, width() / 8);
    const int w = todoCount_ > 99 ? h * 5 / 2 : todoCount_ > 0 ? h * 2 : h * 5 / 4;
    return QRect(qMax(2, width() / 4 - w / 2), height() - h - 3, w, h);
}
bool PetWindow::event(QEvent *event) {
    if (event->type() == QEvent::ToolTip) {
        auto *help = static_cast<QHelpEvent *>(event);
        if (todoChip().contains(help->pos())) {
            auto words = tr("Todo");
            if (todoCount_ > 0) words += QStringLiteral(" · ") + tr("Open tasks: %1 · Lists: %2").arg(todoCount_).arg(todoLists_);
            if (todoLate_ > 0) words += QStringLiteral(" · ") + tr("Overdue: %1").arg(todoLate_);
            QToolTip::showText(help->globalPos(), words, this, todoChip());
            return true;
        }
    }
    if (event->type() == QEvent::ScreenChangeInternal && ready_)
        QTimer::singleShot(0, this, [this] { player_.setRenderSize(qRound(width() * devicePixelRatioF())); });
    return QWidget::event(event);
}
QVector<QRect> PetWindow::screenAreas() const {
    QVector<QRect> areas;
    if (auto *primary = QApplication::primaryScreen()) areas.append(primary->availableGeometry());
    for (auto *screen : QApplication::screens())
        if (screen != QApplication::primaryScreen()) areas.append(screen->availableGeometry());
    return areas;
}
QRect PetWindow::figure() const {
    // Ask the display server: some window managers leave Qt's cached position stale.
    return QRect(nativePos(), size()).adjusted(width() / 4, 0, -width() / 4, 0);
}
QPoint PetWindow::nativePos() const {
    const auto origin = isVisible() ? platform::nativeWindowOrigin(winId()) : std::nullopt;
    if (!origin) return pos();
    // Qt maps a window through the screen it is on, even where the window reaches past that screen.
    const auto *on = screen();
    return on ? fromNative(*origin, on->geometry().topLeft(), on->devicePixelRatio()) : *origin;
}
QPoint PetWindow::fromNative(QPoint native, QPoint screenOrigin, qreal ratio) {
    if (ratio <= 0) return native;
    return screenOrigin + (QPointF(native - screenOrigin) / ratio).toPoint();
}
void PetWindow::relocate(QPoint where) {
    // Crossing to another screen recreates the surface; a drag carries on there, as the pointer is already over it.
    overlay::place(this, where, true);
    if (!platform::layerShellActive() || !windowHandle()) return;
    if (frames_ != windowHandle()) { frames_ = windowHandle(); frames_->installEventFilter(this); }
    awaitingFrame_ = true; frameSyncPending_ = false; ++frameGeneration_;
    windowHandle()->requestUpdate();
}
bool PetWindow::eventFilter(QObject *watched, QEvent *event) {
    if (auto *widget = qobject_cast<QWidget *>(watched); widget && packDrop(widget, event)) return true;
    if (event->type() == QEvent::UpdateRequest && watched == frames_ && awaitingFrame_ && !frameSyncPending_) {
        frameSyncPending_ = true;
        const auto generation = frameGeneration_;
        // The event filter runs before Qt paints/commits the surface. Send the barrier afterwards.
        QTimer::singleShot(0, this, [this, generation] {
            if (generation != frameGeneration_) return;
            platform::layerSync(this, [this, generation] {
                if (generation != frameGeneration_) return;
                awaitingFrame_ = false; frameSyncPending_ = false;
            });
        });
    }
    return QWidget::eventFilter(watched, event);
}
void PetWindow::watchScreen(QScreen *screen) {
    connect(screen, &QScreen::availableGeometryChanged, this, [this] { constrainPosition(); });
    connect(screen, &QScreen::geometryChanged, this, [this] { scheduleDisplayScaleSync(); });
}
void PetWindow::constrainPosition() {
    const auto &touch = player_.touch();
    const auto adjusted = hiding()
        ? touch::hidePosition(edge_, QRect(pos(), size()), screenAreas(),
                              edge_ == touch::Edge::Left ? touch.edgeLeftAt : touch.edgeRightAt, touch.scale)
        : Preferences::visiblePosition(pos(), size(), screenAreas());
    if (pos() != adjusted) relocate(adjusted);
    if (ready_) saveTimer_.start();
}
void PetWindow::setPetSize(int pixels) {
    petSize_ = qBound(Preferences::minSize, pixels, Preferences::maxSize);
    applySize();
}
void PetWindow::applySize() {
    const int size = qRound(petSize_ * displayFactor_);
    setFixedSize(size, size);
    player_.setRenderSize(qRound(size * devicePixelRatioF()));
    if (ready_) constrainPosition();
    emit moved();
}
// Under XWayland the compositor scales X11 clients by its highest output scale, and that changes when a screen
// comes or goes (a tablet as a second monitor). Qt reads the ratio once at start, so its logical pixels then
// stand for more or fewer real ones and the pet visibly resizes. Follow the live value and size the window so
// the pet keeps the size the user chose.
void PetWindow::syncDisplayScale() {
    if (quitting_ || startScale_ <= 0) return;
    const auto now = platform::nativeDisplayScale();
    if (!now) return;
    const qreal factor = qBound(0.25, *now / startScale_, 4.0);
    if (qAbs(factor - displayFactor_) < 0.005) return;
    displayFactor_ = factor;
    applySize();
}
void PetWindow::scheduleDisplayScaleSync() {
    if (startScale_ <= 0) return;
    // The compositor updates the root's resources a little after the screens change.
    for (const int ms : {300, 1500}) QTimer::singleShot(ms, this, &PetWindow::syncDisplayScale);
}
void PetWindow::setClickThrough(bool enabled) {
    if (quitting_) return;
    endDrag();
    clickThrough_ = enabled;
    const QSignalBlocker blocker(clickAction_);
    clickAction_->setChecked(enabled);
    const auto position = pos();
    setWindowFlag(Qt::WindowTransparentForInput, enabled); showAfterFlagChange(position);
    if (enabled) recoveryTimer_.start(Preferences::recoveryMs);
    else recoveryTimer_.stop();
}
void PetWindow::setOnTop(bool enabled) {
    const QSignalBlocker blocker(onTopAction_);
    onTopAction_->setChecked(enabled);
    const auto position = pos();
    setWindowFlag(Qt::WindowStaysOnTopHint, enabled); showAfterFlagChange(position);
    if (ready_) saveTimer_.start();
}
void PetWindow::setAttention(int sessions, int unseen) {
    sessions = qMax(0, sessions); unseen = qBound(0, unseen, sessions);
    if (sessions == attention_ && unseen == unseenAttention_) return;
    unseenAttention_ = unseen;
    if (sessions == attention_) { update(); return; }
    attention_ = sessions;
    setAccessibleDescription(sessions == 1 ? tr("1 session waiting for you")
                             : sessions > 1 ? tr("%1 sessions waiting for you").arg(sessions) : QString());
    update();
}
void PetWindow::setMuted(bool muted) {
    const QSignalBlocker blocker(muteAction_);
    muteAction_->setChecked(muted);
    if (muted == muted_) return;
    muted_ = muted; emit notificationsChanged();
    if (ready_) saveTimer_.start();
}
void PetWindow::snoozeFor(int minutes) {
    snooze_.start(QDateTime::currentMSecsSinceEpoch(), minutes * 60000LL);
    refreshSnoozeMenu(); emit notificationsChanged();
}
void PetWindow::snoozeUntilTurnEnds() { snooze_.startUntilTurnEnds(); refreshSnoozeMenu(); emit notificationsChanged(); }
void PetWindow::snoozeUntilTomorrow() {
    snooze_.start(QDateTime::currentMSecsSinceEpoch(), Snooze::tomorrowMs(eggs_.now()));
    refreshSnoozeMenu(); emit notificationsChanged();
}
void PetWindow::resumeSnooze() { snooze_.resume(); refreshSnoozeMenu(); emit notificationsChanged(); }
void PetWindow::setSnoozeShown(bool snoozed) {
    if (snoozed == snoozeShown_) return;
    snoozeShown_ = snoozed;
    refreshSnoozeMenu(); update(); updateTrayIcon();
    setStatus(statusSessions_, statusAttention_, statusErrors_); // The tooltip says it.
}
void PetWindow::setSound(bool enabled) {
    if (enabled == sound_) return;
    sound_ = enabled; emit notificationsChanged();
    if (ready_) saveTimer_.start();
}
void PetWindow::setBubbles(int level) {
    level = qBound(0, level, 2);
    if (level == bubbles_) return;
    bubbles_ = level; emit notificationsChanged();
    if (ready_) saveTimer_.start();
}
void PetWindow::setAmbientLevel(int level) {
    level = qBound(0, level, 2);
    if (level == ambientLevel()) return;
    ambient_.setLevel(AmbientLevel(level));
    if (ready_) saveTimer_.start();
}
void PetWindow::setActivityStyle(int style) {
    style = qBound(0, style, 2);
    if (style == activityStyle()) return;
    activity_.setStyle(ActivityStyle(style));
    if (ready_) saveTimer_.start();
}
void PetWindow::setBedtimeAnimations(bool enabled) {
    if (bedtimeAnimations_ == enabled) return;
    bedtimeAnimations_ = enabled;
    saveTimer_.start();
}
void PetWindow::setMoodLevel(int level) {
    level = qBound(0, level, 2);
    if (level == moodLevel()) return;
    mood_.setSetting(MoodSetting(level));
    if (ready_) saveTimer_.start();
}
void PetWindow::setTouchEnabled(bool enabled) {
    if (enabled == touchEnabled_) return;
    touchEnabled_ = enabled;
    if (!enabled) { endDrag(); patience_.reset(); }
    if (ready_) saveTimer_.start();
}
void PetWindow::setWanderEnabled(bool enabled) {
    if (enabled == wanderEnabled_) return;
    wanderEnabled_ = enabled;
    if (!enabled && walking()) player_.play("idle", true); // Stops where it is.
    if (ready_) saveTimer_.start();
}
void PetWindow::setRecapEnabled(bool enabled) {
    if (enabled == recapEnabled_) return;
    recapEnabled_ = enabled;
    if (ready_) saveTimer_.start();
}
void PetWindow::setAgentConversations(bool enabled) {
    if (enabled == agentConversations_) return;
    agentConversations_ = enabled;
    writePreferences([enabled](Preferences &preferences) { preferences.agentConversations = enabled; });
    emit agentConversationsChanged(enabled);
}
void PetWindow::setHideMessagePreviews(bool hide) {
    if (hide == hideMessagePreviews_) return;
    hideMessagePreviews_ = hide;
    writePreferences([hide](Preferences &preferences) { preferences.hideMessagePreviews = hide; });
    emit hideMessagePreviewsChanged(hide);
}
QString PetWindow::recapPath() const { return persist_ ? QFileInfo(store_.path()).absolutePath() + "/recap.json" : QString(); }
void PetWindow::finishClockInReminder(QDate day) {
    clockInHandledOn_ = day;
    savePreferences();
}
void PetWindow::setClockInDays(int days) {
    days &= Preferences::everyDay;
    if (days == clockInDays_) return;
    clockInDays_ = days;
    savePreferences();
}
bool PetWindow::setClockInUrl(const QString &url) {
    if (!Preferences::validClockInUrl(url)) return false;
    if (url != clockInUrl_) { clockInUrl_ = url; savePreferences(); }
    clockInAction_->setVisible(!clockInUrl_.isEmpty());
    return true;
}
bool PetWindow::openClockInPage() {
    if (clockInUrl_.isEmpty()) return false;
    if (!openUrl || !openUrl(QUrl(clockInUrl_))) {
        const auto message = tr("Cannot open the clock-in page: %1").arg(clockInUrl_);
        if (tray_.isVisible()) tray_.showMessage(tr("Clock-in"), message, QSystemTrayIcon::Warning);
        else QToolTip::showText(figure().center(), message);
        return false;
    }
    // Going to the page is clocking in: today's reminder has done its job, if it was due at all.
    const auto today = eggs_.now().date();
    if (clockInReminderDue(today)) finishClockInReminder(today);
    return true;
}
void PetWindow::showTrayMessage(const QString &title, const QString &text) {
    if (tray_.isVisible()) tray_.showMessage(title, text, QSystemTrayIcon::NoIcon);
}
void PetWindow::setEasterEggsEnabled(bool enabled) {
    if (enabled == easterEggsEnabled()) return;
    eggs_.setEnabled(enabled);
    if (ready_) saveTimer_.start();
}
void PetWindow::setBirthday(const QString &monthDay) {
    if (monthDay == birthday() || !eggs_.setBirthday(monthDay)) return;
    if (ready_) saveTimer_.start();
}
void PetWindow::setEyeMinutes(int minutes) {
    if (minutes == wellness_.eyeMinutes() || !Wellness::validEyeMinutes(minutes)) return;
    wellness_.setEyeMinutes(minutes);
    if (ready_) saveTimer_.start();
}
void PetWindow::setWaterMinutes(int minutes) {
    if (minutes == wellness_.waterMinutes() || !Wellness::validWaterMinutes(minutes)) return;
    wellness_.setWaterMinutes(minutes);
    if (ready_) saveTimer_.start();
}
void PetWindow::setMovementMinutes(int minutes) {
    if (minutes == wellness_.movementMinutes() || !Wellness::validMovementMinutes(minutes)) return;
    wellness_.setMovementMinutes(minutes);
    if (ready_) saveTimer_.start();
}
void PetWindow::showAfterFlagChange(QPoint position) {
    // Changing window flags hides the window; a hidden pet stays hidden until shown.
    if (!petHidden()) { overlay::prepare(this, windowFlags() & Qt::WindowStaysOnTopHint, true); show(); relocate(position); }
}
void PetWindow::recover() {
    if (quitting_) return;
    slide_.stop();
    applyPresence(presence_.setUserHidden(false));
    if (hiding() || walking()) player_.play("idle", true); // Out from behind the edge, or off a walk, to be placed in plain view.
    setClickThrough(false);
    relocate(Preferences::visiblePosition({-1000000, -1000000}, size(), screenAreas()));
    show(); raise();
}
void PetWindow::setTrayAvailable(bool available) {
    presence_.setTrayAvailable(available);
    showAction_->setEnabled(available);
    showAction_->setToolTip(available ? QString() : tr("Hiding needs a system tray to show the pet again"));
    tray_.setVisible(available);
    if (!available) applyPresence(presence_.setUserHidden(false));
}
void PetWindow::setPetHidden(bool hidden) {
    if (quitting_) return;
    applyPresence(presence_.setUserHidden(hidden));
    const QSignalBlocker blocker(showAction_);
    showAction_->setChecked(!petHidden()); // Refused without a tray.
}
void PetWindow::applyPresence(Presence::Action action) {
    if (action == Presence::Action::Quit) { requestQuit(); return; }
    if (action == Presence::Action::None) return;
    const bool hidden = action == Presence::Action::Hide;
    {
        const QSignalBlocker blocker(showAction_);
        showAction_->setChecked(!hidden);
    }
    if (hidden) {
        endDrag();
        if (clickThrough_) setClickThrough(false);
        if (walking()) player_.play("idle", true); // Nobody would see where it went.
        hide();
        player_.setPaused(true); // Nobody sees it; sessions keep driving its state.
    } else {
        const auto position = pos();
        show(); relocate(position); raise();
        player_.setPaused(false);
        constrainPosition();
    }
    syncBehavior();
    emit presenceChanged();
}
void PetWindow::syncBehavior() {
    stage_.update([this](behavior::Context &c) {
        c.visible = !petHidden();
        c.moving = walking() || sliding() || flying();
    });
}
void PetWindow::updatePresence(int sessions, qint64 now) {
    if (quitting_) return;
    // The idle policy may have changed from the command line since it was read.
    if (presence_.idleDeadline() && now >= presence_.idleDeadline()) refreshStartup();
    applyPresence(presence_.update(sessions, now));
}
void PetWindow::setStatus(int sessions, int attention, int errors) {
    statusSessions_ = sessions; statusAttention_ = attention; statusErrors_ = errors;
    QString text = sessions == 0 ? tr("Agent Pet — idle") : sessions == 1 ? tr("Agent Pet — 1 session")
                                 : tr("Agent Pet — %1 sessions").arg(sessions);
    if (attention > 0) text += " · " + (attention == 1 ? tr("1 needs attention") : tr("%1 need attention").arg(attention));
    if (errors > 0) text += " · " + (errors == 1 ? tr("1 tool error") : tr("%1 tool errors").arg(errors));
    if (snoozeShown_) text += " · " + tr("snoozed");
    if (tray_.toolTip() != text) tray_.setToolTip(text);
    // Redraw only on a change: every icon update is a D-Bus round trip on desktop trays.
    const int badge = qBound(0, attention, 9);
    if (badge == trayAttention_ && (errors > 0) == trayError_ && (unseenAttention_ > 0) == trayUnseen_) return;
    trayAttention_ = badge; trayError_ = errors > 0; trayUnseen_ = unseenAttention_ > 0;
    updateTrayIcon();
}
void PetWindow::updateTrayIcon() {
    constexpr int size = 64;
    QPixmap icon(size, size); icon.fill(Qt::transparent);
    QPainter painter(&icon);
    painter.setRenderHint(QPainter::SmoothPixmapTransform); painter.setRenderHint(QPainter::Antialiasing);
    if (!trayBase_.isNull()) {
        const auto scaled = trayBase_.size().scaled(size, size, Qt::KeepAspectRatio);
        painter.drawPixmap(QRect(QPoint((size - scaled.width()) / 2, (size - scaled.height()) / 2), scaled), trayBase_);
    } else {
        painter.setBrush(QColor("#fff2cf")); painter.setPen(QColor("#453324"));
        painter.drawRoundedRect(QRect(8, 8, size - 16, size - 16), 12, 12);
    }
    // Tray icons are tiny: the dot takes the top-right corner, larger than on the pet.
    const QRect badge(size * 9 / 16, 1, size * 7 / 16 - 1, size * 7 / 16 - 1);
    if (trayAttention_ > 0) drawBadge(painter, badge, attentionColor(trayUnseen_), trayAttention_ > 1 ? QString::number(trayAttention_) : "!");
    else if (trayError_) drawBadge(painter, badge, QColor("#c92a2a"), "!");
    else if (snoozeShown_) drawBadge(painter, badge, QColor("#5c7cfa"), "z");
    painter.end();
    tray_.setIcon(QIcon(icon));
}
void PetWindow::refreshStartup() {
    if (!persist_) return;
    const auto preferences = store_.load();
    autostart_ = preferences.autostart; presence_.setPolicy(preferences.whenIdle);
}
void PetWindow::setAutostart(bool enabled) {
    autostart_ = enabled;
    writePreferences([enabled](Preferences &preferences) { preferences.autostart = enabled; });
}
void PetWindow::setWhenIdle(IdlePolicy policy) {
    presence_.setPolicy(policy);
    writePreferences([policy](Preferences &preferences) { preferences.whenIdle = policy; });
}
void PetWindow::migrateLegacyPet() {
    if (!persist_ || PetLibrary::shared().active() != "vpet" || !PetLibrary::shared().retiredPet(pet_)) return;
    setPet("vpet");
    auto *notice = new QMessageBox(QMessageBox::Information, tr("Pets have moved to the gallery"),
        tr("Agent Pet now includes only VPet. Additional pets are available as separate packs. "
           "Import them from the <a href=\"https://github.com/WindyWin/agent-pet-gallery/releases\">pet gallery</a>. "
           "VPet is selected for now."), QMessageBox::Ok, this);
    notice->setTextFormat(Qt::RichText);
    notice->setTextInteractionFlags(Qt::TextBrowserInteraction);
    notice->setAttribute(Qt::WA_DeleteOnClose);
    notice->open();
}
bool PetWindow::setPet(const QString &id) {
    if (!Preferences::validPet(id)) return false;
    const auto before = pet_;
    pet_ = id;
    if (writePreferences([id](Preferences &preferences) { preferences.pet = id; })) return true;
    pet_ = before; // Not saved, so a restart would show the old pet: do not pretend otherwise.
    return false;
}
bool PetWindow::choosePet(const QString &id) {
    if (!setPet(id)) return false;
    // Choosing the pet that already runs leaves nothing to restart for.
    restart::need(restart::Pet, id != PetLibrary::shared().active());
    return true;
}
void PetWindow::requestRestart() {
    if (quitting_) return;
    // A restart started while Settings is open (Restart now, or using a pack imported from it) reopens it there.
    const auto *navigation = settingsDialog_ && settingsDialog_->isVisible()
        ? settingsDialog_->findChild<QListWidget *>("settingsNavigation") : nullptr;
    settingsTab_ = navigation ? navigation->currentRow() : -1;
    restarting_ = true;
    requestQuit();
}
QStringList PetWindow::relaunchArguments() const {
    QStringList arguments;
    if (settingsTab_ >= 0) arguments << "--settings-tab" << QString::number(settingsTab_);
    if (const int reasons = restart::pending()) arguments << "--restarted" << QString::number(reasons);
    return arguments;
}
QString PetWindow::restartedNote(int reasons) const {
    const auto &library = PetLibrary::shared();
    // A chosen pet that could not be shown is explained in Settings' picker, not claimed here.
    if ((reasons & restart::Pet) && pet_ == library.active())
        for (const auto &info : library.pets())
            if (info.id == pet_) return tr("Now showing %1.").arg(info.name);
    if (reasons & restart::Plugins) return tr("Plugin changes applied.");
    if (reasons & restart::Packs) return tr("Pack changes applied.");
    return {};
}
QString PetWindow::pendingRestartText(int reasons) const {
    QStringList parts;
    if (reasons & restart::Pet) {
        QString name = pet_;
        for (const auto &info : PetLibrary::shared().pets()) if (info.id == pet_) name = info.name;
        parts << tr("the chosen pet (%1)").arg(name);
    }
    if (reasons & restart::Plugins) parts << tr("plugin changes");
    if (reasons & restart::Packs) parts << tr("installed, updated or removed packs");
    if (parts.isEmpty()) return {};
    //: %1 = a comma-separated list such as "plugin changes, installed, updated or removed packs".
    return restart::available() ? tr("Waiting for a restart: %1.").arg(parts.join(", "))
                                : tr("Restart Agent Pet to apply: %1.").arg(parts.join(", "));
}
void PetWindow::pluginsChosen() {
    auto chosen = plugins_, loaded = startPlugins_;
    chosen.sort(); loaded.sort();
    restart::need(restart::Plugins, chosen != loaded);
}
void PetWindow::promptRestart() {
    const int reasons = restart::pending();
    if (quitting_ || !restart::available() || !(reasons & ~declinedRestart_)) return;
    auto *box = new QMessageBox(QMessageBox::Question, tr("Restart Agent Pet?"), pendingRestartText(reasons), QMessageBox::NoButton, this);
    // macOS ignores a message box's title, so the text says everything and tests find it by name.
    box->setObjectName("restartPrompt");
    box->setAttribute(Qt::WA_DeleteOnClose); box->setTextFormat(Qt::PlainText);
    box->setInformativeText(tr("Restart now to apply these changes, or later: they apply the next time Agent Pet starts."));
    auto *now = box->addButton(tr("Restart now"), QMessageBox::AcceptRole);
    box->addButton(tr("Later"), QMessageBox::RejectRole);
    box->setDefaultButton(now);
    connect(box, &QMessageBox::finished, this, [this, box, now, reasons] {
        if (box->clickedButton() == now) restart::now();
        else declinedRestart_ |= reasons;
    });
    box->open();
}
void PetWindow::offerPack(QWidget *parent, const PackChange &change) {
    auto &library = PetLibrary::shared();
    const bool available = restart::available();
    const auto name = change.name.isEmpty() ? change.id : change.name;
    auto *box = new QMessageBox(parent ? parent : this);
    box->setObjectName("packOffer"); // macOS ignores the title set below.
    box->setAttribute(Qt::WA_DeleteOnClose); box->setTextFormat(Qt::PlainText); box->setIcon(QMessageBox::Question);
    std::function<void()> accept;
    QString acceptText;
    const bool newPack = !change.update && !change.removed;
    if (newPack && change.kind == "pet") {
        box->setWindowTitle(tr("Pet installed"));
        box->setText(tr("%1 is installed.").arg(name));
        box->setInformativeText(available ? tr("Use it now? Agent Pet restarts to show it.") : tr("Use it from the next start?"));
        acceptText = available ? tr("Use %1 now").arg(name) : tr("Use %1").arg(name);
        accept = [this, id = change.id] {
            if (!choosePet(id)) {
                warn(this, tr("Cannot save the pet choice"),
                     tr("Agent Pet could not write its settings file, so the pet was not changed. Check that the file is not locked "
                        "or read-only, then try again."));
                return;
            }
            restart::now();
        };
    } else if (newPack && change.kind == "plugin") {
        const bool forRunning = change.pet.isEmpty() || change.pet == library.active();
        box->setWindowTitle(tr("Plugin installed"));
        box->setText(tr("%1 is installed.").arg(name));
        if (!plugins_.contains(change.id) && plugins_.size() >= Preferences::maxPlugins) {
            box->setIcon(QMessageBox::Information);
            box->setInformativeText(tr("%1 plugins are already on. Turn one off in Settings › Plugins to use this one.").arg(Preferences::maxPlugins));
        } else {
            box->setInformativeText(!forRunning ? tr("It is for the pet %1 and loads while that pet runs. Turn it on?").arg(change.pet)
                                    : available ? tr("Turn it on now? Agent Pet restarts to load it.")
                                                : tr("Turn it on from the next start?"));
            acceptText = forRunning && available ? tr("Turn on now") : tr("Turn on");
            accept = [this, id = change.id, forRunning] {
                if (!plugins_.contains(id) && !setPlugins(plugins_ + QStringList{id})) {
                    warn(this, tr("Plugin installed"), tr("Could not save the plugin choice. Check the settings file and try again."));
                    return;
                }
                pluginsChosen();
                if (forRunning) restart::now(); // A plugin for another pet shows nothing new until that pet runs.
            };
        }
    } else {
        // An update or a removal matters now only for the pet or a plugin this run shows.
        const bool inUse = change.kind == "pet" ? change.id == library.active() || change.id == pet_ : startPlugins_.contains(change.id);
        box->setWindowTitle(change.removed ? tr("Pack removed") : tr("Pack updated"));
        box->setText(change.removed ? tr("%1 is removed when Agent Pet restarts.").arg(name)
                                    : tr("%1 is updated when Agent Pet restarts.").arg(name));
        if (inUse && available) {
            box->setInformativeText(tr("Restart now to apply it?"));
            acceptText = tr("Restart now");
            accept = [] { restart::now(); };
        } else box->setIcon(QMessageBox::Information);
    }
    if (accept) {
        auto *yes = box->addButton(acceptText, QMessageBox::AcceptRole);
        box->addButton(tr("Later"), QMessageBox::RejectRole);
        box->setDefaultButton(yes);
        connect(box, &QMessageBox::finished, this, [box, yes, accept] { if (box->clickedButton() == yes) accept(); });
    } else box->addButton(tr("OK"), QMessageBox::AcceptRole);
    box->open();
}
bool PetWindow::setPlugins(const QStringList &ids) {
    QStringList choice;
    for (const auto &id : ids)
        if (Preferences::validPet(id) && !choice.contains(id) && choice.size() < Preferences::maxPlugins) choice.append(id);
    if (!writePreferences([&choice](Preferences &preferences) { preferences.plugins = choice; })) return false;
    plugins_ = choice;
    return true;
}
void PetWindow::packRemoved(const QString &, const QString &) {
    // Removal is only queued. Keep the running and saved selections unchanged;
    // applyPending clears a plugin selection only when committing its removal.
    // Startup falls back to VPet if the selected pet pack is actually removed.
}
bool PetWindow::savePreferences() { return writePreferences([](Preferences &) {}); }
bool PetWindow::writePreferences(const std::function<void(Preferences &)> &change) {
    if (!persist_ || !ready_) return true;
    // Start from the file: `agent-pet autostart` may have changed the startup keys meanwhile.
    auto preferences = store_.load();
    preferences.size = petSize_; preferences.position = pos(); preferences.hasPosition = true;
    preferences.onTop = windowFlags().testFlag(Qt::WindowStaysOnTopHint);
    preferences.muted = muted_; preferences.sound = sound_; preferences.bubbles = bubbles_;
    preferences.ambient = ambientLevel(); preferences.activity = activityStyle(); preferences.mood = moodLevel(); preferences.turns = mood_.turns();
    preferences.touch = touchEnabled_; preferences.wander = wanderEnabled_; preferences.todoCounter = todoCounter_; preferences.todoReminders = todoReminders_; preferences.easterEggs = easterEggsEnabled(); preferences.birthday = birthday();
    preferences.bedtimeAnimations = bedtimeAnimations_;
    preferences.eyeMinutes = wellness_.eyeMinutes(); preferences.waterMinutes = wellness_.waterMinutes();
    preferences.movementMinutes = wellness_.movementMinutes();
    preferences.reminderSchedule = eggs_.reminderSchedule();
    preferences.recap = recapEnabled_;
    preferences.clockInReminder = clockInReminder_; preferences.clockInHandledOn = clockInHandledOn_;
    preferences.clockInDays = clockInDays_; preferences.clockInUrl = clockInUrl_;
    change(preferences);
    autostart_ = preferences.autostart; presence_.setPolicy(preferences.whenIdle);
    return store_.save(preferences);
}
void PetWindow::moveEvent(QMoveEvent *event) {
    QWidget::moveEvent(event);
    if (ready_) saveTimer_.start();
    emit moved();
}
void PetWindow::paintEvent(QPaintEvent *) {
    QPainter painter(this);
    painter.setRenderHint(QPainter::SmoothPixmapTransform);
    if (player_.pixmap().isNull()) {
        painter.setBrush(QColor("#fff2cf")); painter.setPen(QColor("#453324"));
        painter.drawRoundedRect(rect().adjusted(4, 4, -4, -4), 20, 20);
        painter.drawText(rect().adjusted(16, 16, -16, -16), Qt::AlignCenter | Qt::TextWordWrap,
                         tr("Artwork unavailable\nRight-click for controls"));
        return;
    }
    const auto size = player_.pixmap().size().scaled(this->size(), Qt::KeepAspectRatio);
    painter.drawPixmap(QRect(QPoint((width() - size.width()) / 2, (height() - size.height()) / 2), size), player_.pixmap());
    if (attention_ > 0) {
        // Persistent attention badge: stays until the observed request resolves, greyed once it has been seen.
        const int diameter = qMax(16, width() / 8);
        const QRect badge(width() * 3 / 4 - diameter / 2, height() / 8, diameter, diameter);
        drawBadge(painter, badge, attentionColor(unseenAttention_ > 0), attention_ > 1 ? QString::number(qMin(attention_, 9)) : "!");
    }
    if (const auto chip = todoChip(); !chip.isEmpty()) drawTodoChip(painter, chip, todoCount_, todoLate_ > 0);
    if (snoozeShown_) {
        // A small "z" beside the attention badge, or in its place.
        const int diameter = qMax(14, width() / 10);
        const int x = width() * 3 / 4 - diameter / 2 - (attention_ > 0 ? qMax(16, width() / 8) + 2 : 0);
        drawBadge(painter, QRect(x, height() / 8, diameter, diameter), QColor("#5c7cfa"), "z");
    }
}
void PetWindow::requestQuit() {
    if (quitting_) { qApp->quit(); return; }
    beginQuit();
}
void PetWindow::beginQuit(const QString &remark) {
    if (quitting_) return;
    slide_.stop(); endDrag(); setClickThrough(false); savePreferences(); quitting_ = true;
    stopWalk();
    player_.release();
    emit quitRequested(); // Monitoring stops here; closing settings never reaches this.
    if (settingsDialog_) settingsDialog_->close();
    if (previewDialog_) previewDialog_->close();
    if (aboutDialog_) aboutDialog_->close();
    menu_.setEnabled(false);
    syncBehavior(); // A hidden pet quits at once: no one would see the closing animation.
    if (!petHidden()) {
        player_.setPaused(false);
        if (!remark.isEmpty()) quitNote_.say(remark, figure(), screenAreas());
    }
    quitTimer_.start();
    // Pestered into leaving, it complains first: the annoyed cue, a moment to read the remark, then quit-angry.
    stage_.runtime().submit({"lifecycle", "quit", remark.isEmpty() ? "quit" : "annoyed", behavior::Policy::Shutdown});
}
void PetWindow::closeEvent(QCloseEvent *event) { event->ignore(); requestQuit(); }
void PetWindow::contextMenuEvent(QContextMenuEvent *event) { menu_.popup(event->globalPos()); }
void PetWindow::mousePressEvent(QMouseEvent *event) {
    if (event->button() != Qt::LeftButton || quitting_) return;
    // The chip is a button of its own: pressing it neither drags nor pets.
    if (todoChip().contains(event->position().toPoint())) { chipPressed_ = true; return; }
    if (!tapTouch_.isEmpty()) endDrag();
    if (flight_) land(); // Caught in mid-air.
    slide_.stop(); // Caught on its way to the edge.
    dragging_ = true;
    dragStarted_ = false; petStarted_ = false; fallbackDrag_ = false;
    pressPointer_ = event->globalPosition().toPoint(); pressTimer_.start(); samples_.clear();
    // A pet hiding at an edge is only partly there; it can be dragged back out, not petted.
    pressTouch_ = touchEnabled_ && !hiding() ? player_.touchAt(event->position(), width()) : QString();
    pressTap_ = touchEnabled_ && !hiding() ? player_.touchAt(event->position(), width(), true) : QString();
    dragOffset_ = event->globalPosition().toPoint() - nativePos();
    dragTimer_.start();
}
void PetWindow::mouseMoveEvent(QMouseEvent *event) {
    if (!dragging_ || !(event->buttons() & Qt::LeftButton)) return;
    if (!dragStarted_) {
        const auto delta = event->globalPosition().toPoint() - pressPointer_;
        if (pressTimer_.elapsed() <= touch::dragHoldMs) return;
        const int threshold = touch::dragDistance;
        if (QPointF::dotProduct(delta, delta) < threshold * threshold) return;
        dragStarted_ = true;
        samples_.clear();
        samples_.append({pressTimer_.elapsed(), nativePos()});
        player_.beginDrag();
        // Ask the compositor to move only after an intentional drag. Layer surfaces follow the pointer.
        fallbackDrag_ = platform::layerShellActive() || !windowHandle()->startSystemMove();
    }
    if (fallbackDrag_) {
        if (awaitingFrame_) return; // These coordinates still refer to the previous surface position.
        const auto target = event->globalPosition().toPoint() - dragOffset_;
        if (target != pos()) relocate(target);
    }
}
void PetWindow::endDrag(bool released) {
    if (flight_) land(); // Hiding, quitting or click-through: put it down where it is.
    if (!tapTouch_.isEmpty()) { tapTouch_.clear(); player_.release(); }
    if (!dragging_) return;
    const bool wasDrag = dragStarted_;
    const bool wasPet = petStarted_;
    const auto touched = touchEnabled_ ? pressTap_ : QString();
    // A release can arrive between polls. Include its actual position/time so a quick flick
    // is not lost, and a pause before release cannot reuse an old movement sample.
    if (released && wasDrag) samples_.append({pressTimer_.elapsed(), nativePos()});
    pressTap_.clear();
    dragging_ = false; dragStarted_ = false; petStarted_ = false; fallbackDrag_ = false; dragTimer_.stop(); pressTouch_.clear();
    patience_.petting(false, touchClock_.elapsed());
    patience_.dragging(false, touchClock_.elapsed());
    // A short press reacts where it landed; outside touch regions it opens sessions.
    const bool click = released && !wasDrag && !wasPet;
    if (released && wasDrag) letGo(touch::velocity(samples_));
    else if (click && !touched.isEmpty()) {
        tapTouch_ = touched;
        player_.hold(tapTouch_);
        constrainPosition();
    }
    else { player_.release(); constrainPosition(); }
    samples_.clear();
    emit moved(); // Popups skipped the drag; put them beside the pet now.
    // Wait for the window manager to release its move grab: a popup opened while it
    // holds the pointer cannot take its own grab and closes at once.
    if (click && touched.isEmpty()) QTimer::singleShot(150, this, &PetWindow::sessionsRequested);
}
void PetWindow::letGo(QPointF velocity) {
    if (quitting_) return;
    const auto &touch = player_.touch();
    const auto fall = velocity.x() < 0 ? touch.fallLeft : touch.fallRight;
    if (touchEnabled_ && !quitting_ && !fall.isEmpty() && qHypot(velocity.x(), velocity.y()) >= touch::throwSpeed) {
        if (patience_.thrown(touchClock_.elapsed())) { beginQuit(Pet::tr("I've been falling for thirty minutes")); return; }
        // The fall replaces the drag as what is held, so session changes still wait for the landing.
        const QRect window(nativePos(), size());
        player_.hold(fall);
        flight_.emplace(window.topLeft(), velocity, touch::areaFor(window, screenAreas()), size());
        flightClock_.start(); flightTimer_.start();
        return;
    }
    player_.release();
    // Only an idle pet hides; one with work to show stays in view.
    const auto edge = touchEnabled_ ? touch::pushedEdge(QRect(nativePos(), size()), screenAreas()) : touch::Edge::None;
    const auto hide = edge == touch::Edge::Left ? touch.edgeLeft : edge == touch::Edge::Right ? touch.edgeRight : QString();
    if (!hide.isEmpty() && stage_.runtime().admits(edgeIntent(hide))) { slideToEdge(edge); return; }
    constrainPosition();
}
void PetWindow::slideToEdge(touch::Edge edge) {
    if (quitting_) return;
    const auto &touch = player_.touch();
    slideTo(touch::hidePosition(edge, QRect(nativePos(), size()), screenAreas(),
                                edge == touch::Edge::Left ? touch.edgeLeftAt : touch.edgeRightAt, touch.scale), edge);
}
void PetWindow::slideTo(QPoint target, touch::Edge hide) {
    slideEdge_ = hide;
    slide_.stop();
    slide_.setStartValue(nativePos()); slide_.setEndValue(target);
    slide_.start();
}
void PetWindow::setConversationsAvailable(bool available) { conversationsAction_->setVisible(available); }
bool PetWindow::canWander(const Move &move) const {
    // Native Wayland leaves window placement to the compositor, so the pet could not go anywhere,
    // unless it is a layer-shell surface that places itself.
    if (!wanderEnabled_ || !wanderHolds_.isEmpty() || quitting_ || petHidden() || !isVisible() || hiding() || dragging_ || flight_ || sliding()
        || (QGuiApplication::platformName().startsWith("wayland") && !platform::layerShellActive()))
        return false;
    if (!move.mood.isEmpty() && move.mood != player_.mood()) return false;
    const QRect window(nativePos(), size());
    return wander::fits(move, wander::distances(window, touch::areaFor(window, screenAreas()), player_.moveScale()));
}
void PetWindow::startWalk(const Move &move) {
    walk_ = move.state; walkClock_.invalidate();
    // A climb first leaps onto its wall: the screen edge then cuts the artwork where the hands hold on.
    if (!move.wall.isEmpty())
        slideTo(touch::hidePosition(move.wall == "left" ? touch::Edge::Left : touch::Edge::Right, QRect(nativePos(), size()),
                                    screenAreas(), move.at, player_.moveScale()), touch::Edge::None);
    walkTimer_.start();
}
void PetWindow::walkStep() {
    const auto *walk = player_.move(walk_);
    if (!walk || player_.state() != walk_) { stopWalk(); return; }
    // Only the loop phase travels; the start and end play on the spot, and a paused, sliding or held pet waits.
    if (player_.paused() || player_.phase() != "loop" || sliding() || dragging_) { walkClock_.invalidate(); return; }
    if (!walkClock_.isValid()) { walkClock_.start(); walkPosition_ = pos(); return; }
    if (walkPosition_.toPoint() != pos()) walkPosition_ = pos(); // Moved by something else, such as a screen change.
    walkPosition_ += wander::step(*walk, width(), player_.moveScale(), walkClock_.restart());
    relocate(walkPosition_.toPoint());
    // Short of the screen edge, or of the top or bottom for a climb, it stops and plays its end.
    const QRect window(pos(), size());
    if (!wander::keeps(*walk, wander::distances(window, touch::areaFor(window, screenAreas()), player_.moveScale())))
        player_.finish();
}
void PetWindow::stopWalk() {
    walkTimer_.stop();
    const auto *walk = player_.move(walk_);
    walk_.clear();
    // A climber clings partly past the screen edge; off the wall it steps back into plain view. A drag or a
    // fall owns the position instead.
    if (walk && !walk->wall.isEmpty() && !dragging_ && !flight_ && !quitting_)
        slideTo(Preferences::visiblePosition(pos(), size(), screenAreas()), touch::Edge::None);
}
void PetWindow::land() {
    flightTimer_.stop();
    if (!flight_) return;
    flight_.reset();
    player_.release(); // Plays the landing, then whatever sessions asked for meanwhile.
    constrainPosition();
}
void PetWindow::entered(const QString &state) {
    if (walking() && state != walk_) stopWalk();
    if (const auto *move = player_.move(state); move && !walking() && !dragging_ && !flight_) startWalk(*move);
    const auto &touch = player_.touch();
    const auto edge = state.isEmpty() ? touch::Edge::None
        : state == touch.edgeLeft ? touch::Edge::Left : state == touch.edgeRight ? touch::Edge::Right : touch::Edge::None;
    if (edge == edge_) return;
    edge_ = edge;
    // Into hiding, or back out because something else is showing. A drag in progress owns the position.
    if (!dragging_) constrainPosition();
}
void PetWindow::mouseReleaseEvent(QMouseEvent *event) {
    if (event->button() != Qt::LeftButton) return;
    if (std::exchange(chipPressed_, false)) {
        if (todoChip().contains(event->position().toPoint())) emit todoRequested();
        return;
    }
    endDrag(true);
}
void PetWindow::keyPressEvent(QKeyEvent *event) {
    if (eggs_.key(event->key()) && !quitting_) eggs_.surprise("konami");
    QWidget::keyPressEvent(event);
}

void PetWindow::setUpdates(updates::Controller *controller) {
    updates_ = controller;
    // "Updates…" always sits under More; a waiting update also shows at the top level.
    const auto refresh = [this] {
        const auto text = updates_ ? updates_->indicator() : QString();
        updatesItem_->setVisible(updates_);
        updateAction_->setText(text); updateAction_->setVisible(updates_ && updates_->waiting());
    };
    refresh();
    if (controller) connect(controller, &updates::Controller::changed, this, refresh);
}
void PetWindow::showSettings() {
    if (settingsDialog_) {
        settingsDialog_->show();
        settingsDialog_->raise();
        settingsDialog_->activateWindow();
        return;
    }
    auto *dialog = new SettingsDialog(this); settingsDialog_ = dialog;
    dialog->setAcceptDrops(true); dialog->installEventFilter(this);
    dialog->setAttribute(Qt::WA_DeleteOnClose); dialog->setWindowTitle(tr("Agent Pet settings"));
    auto *outer = new QVBoxLayout(dialog);
    outer->setContentsMargins(14, 12, 14, 12);
    outer->setSpacing(10);
    auto *pages = new SettingsPages(tr("Settings sections"), dialog);
    outer->addWidget(pages, 1);
    auto *petPage = pages->addPage(tr("Pet"));
    auto *alertsPage = pages->addPage(tr("Alerts and reminders"));
    auto *agentsPage = pages->addPage(tr("Agents"));
    auto *pluginsPage = pages->addPage(tr("Plugins"));
    auto *generalPage = pages->addPage(tr("General"));

    auto &library = PetLibrary::shared();
    auto *layout = settingsSection(petPage, tr("Appearance"));
    const auto activePet = library.info(library.active());
    if (!activePet.id.isEmpty()) {
        auto *currentPet = new QWidget(dialog);
        auto *currentLayout = new QHBoxLayout(currentPet);
        currentLayout->setContentsMargins(0, 0, 0, 0);
        currentLayout->setSpacing(12);
        auto preview = packPreview(activePet.preview);
        if (preview.isNull()) preview = player_.pixmap();
        if (!preview.isNull()) {
            auto *artwork = new QLabel(currentPet);
            artwork->setObjectName("settingsPetArt");
            artwork->setFixedSize(76, 76);
            artwork->setAlignment(Qt::AlignCenter);
            artwork->setPixmap(preview.scaled(64, 64, Qt::KeepAspectRatio, Qt::SmoothTransformation));
            currentLayout->addWidget(artwork);
        }
        auto *name = settingsNote(activePet.name, currentPet);
        auto nameFont = name->font();
        nameFont.setBold(true);
        name->setFont(nameFont);
        currentLayout->addWidget(name, 1);
        layout->addRow(tr("Current pet"), currentPet);
    }
    auto *size = new QSpinBox(dialog); size->setRange(Preferences::minSize, Preferences::maxSize); size->setSingleStep(20); size->setSuffix(" px"); size->setValue(petSize_);
    size->setAccessibleName(tr("Pet size"));
    size->setObjectName("petSize");
    layout->addRow(tr("&Size"), size);
    connect(size, &QSpinBox::valueChanged, this, &PetWindow::setPetSize);
    auto *top = new QCheckBox(tr("Always on &top"), dialog); top->setChecked(onTopAction_->isChecked()); layout->addRow(top);
    connect(top, &QCheckBox::toggled, this, &PetWindow::setOnTop);
    connect(onTopAction_, &QAction::toggled, top, &QCheckBox::setChecked);
    auto *todoCounter = new QCheckBox(tr("Show to&do counter"), dialog);
    todoCounter->setObjectName("todoCounter"); todoCounter->setChecked(todoCounter_);
    todoCounter->setToolTip(tr("The number of open tasks at the pet's feet. Click it to open the todo list."));
    layout->addRow(todoCounter);
    connect(todoCounter, &QCheckBox::toggled, this, &PetWindow::setTodoCounterShown);
    // Shown once there is a choice; the chosen pet appears on the next start.
    if (const auto pets = PetLibrary::shared().pets(); pets.size() > 1 || pet_ != PetLibrary::shared().active()) {
        auto *picker = new PetPicker(pets, pet_, library.active(), dialog, [this](const QString &id) { return choosePet(id); });
        layout->addRow(picker);
    }
    layout = settingsSection(petPage, tr("Behavior"));
    auto *ambient = new QComboBox(dialog);
    ambient->addItems({tr("Off"), tr("Subtle"), tr("Lively")});
    ambient->setCurrentIndex(ambientLevel()); ambient->setAccessibleName(tr("Idle animation"));
    ambient->setToolTip(tr("What the pet does on its own while no agent needs it: fidgets, alternate idle loops, wandering,\n"
                        "and dozing off after about ten quiet minutes. Any agent activity ends it at once."));
    if (!player_.idleRoutine().isEmpty())
        ambient->setToolTip(tr("This pet follows its ordered idle routine at the same pace in Subtle and Lively.\n"
                              "It sleeps after about ten quiet minutes. Agent activity restarts the routine."));
    const auto idleRoutine = tr("Follows this pet’s idle routine.");
    addSettingsChoice(layout, tr("&Idle animation"), ambient, {tr("Keeps the pet still while idle."),
        player_.idleRoutine().isEmpty() ? tr("Fidgets about once a minute.") : idleRoutine,
        player_.idleRoutine().isEmpty() ? tr("Fidgets every 15–25 seconds.") : idleRoutine});
    connect(ambient, &QComboBox::currentIndexChanged, this, &PetWindow::setAmbientLevel);
    auto *activity = new QComboBox(dialog);
    activity->addItems({tr("Classic"), tr("Subtle"), tr("Playful")});
    activity->setCurrentIndex(activityStyle()); activity->setAccessibleName(tr("Active animation"));
    activity->setToolTip(tr("How the pet thinks, reads and works while an agent is busy: alternate loops now and then,\n"
                         "staying at its desk through short thinking pauses, and (Playful) small reactions.\n"
                         "Independent of Idle animation. Requests, errors and finished turns still show at once:\n"
                         "it never delays alerts."));
    addSettingsChoice(layout, tr("&Active animation"), activity, {tr("Uses one loop per activity."),
        tr("Varies the animation and stays at the desk during short pauses."),
        tr("Adds pen spinning and small reactions.")});
    connect(activity, &QComboBox::currentIndexChanged, this, &PetWindow::setActivityStyle);
    auto *bedtime = new QCheckBox(tr("Follow bedtime animations"), dialog);
    bedtime->setObjectName("bedtimeAnimations"); bedtime->setAccessibleName(tr("Follow bedtime animations"));
    bedtime->setChecked(bedtimeAnimations_);
    bedtime->setToolTip(tr("From the Sleep reminder time until 06:00, use tired working and completion animations\n"
                          "when available, and sleep while idle. Independent of reminder notifications and mood."));
    layout->addRow(bedtime);
    connect(bedtime, &QCheckBox::toggled, this, &PetWindow::setBedtimeAnimations);
    auto *wander = new QCheckBox(tr("Walk, crawl and climb along the screen after a while"), dialog);
    wander->setChecked(wanderEnabled_); wander->setAccessibleName(tr("Wandering"));
    wander->setToolTip(tr("After about four quiet minutes the idle pet sometimes walks or crawls along the screen, and\n"
                       "climbs up or down a screen edge it has reached, then steps back into view. It goes with the\n"
                       "idle animation, so Off above keeps it still too. Native Wayland sessions cannot move it.\n"
                       "Off, the pet stays where you put it."));
    layout->addRow(wander);
    connect(wander, &QCheckBox::toggled, this, &PetWindow::setWanderEnabled);
    auto *mood = new QComboBox(dialog);
    mood->addItems({tr("Off"), tr("Cheerful only"), tr("Full")});
    mood->setCurrentIndex(moodLevel()); mood->setAccessibleName(tr("Mood"));
    mood->setToolTip(tr("Whether finished turns and tool errors change how the idle pet looks. The mood fades\n"
                     "back to neutral over a few quiet minutes."));
    addSettingsChoice(layout, tr("M&ood"), mood, {tr("Keeps a neutral expression."),
        tr("Looks happy after several completed turns."), tr("Also looks droopy after repeated tool errors.")});
    connect(mood, &QComboBox::currentIndexChanged, this, &PetWindow::setMoodLevel);
    auto *touch = new QCheckBox(tr("React to &petting, throwing and screen edges"), dialog);
    touch->setChecked(touchEnabled_); touch->setAccessibleName(tr("Touch reactions"));
    touch->setToolTip(tr("Hold the pet still on its head, cheek or body to pet it. Let go while dragging fast and it\n"
                      "falls to the bottom of the screen. Push it past the left or right edge while it idles and it\n"
                      "hides there until an agent needs it. Off, the pet is only dragged."));
    layout->addRow(touch);
    connect(touch, &QCheckBox::toggled, this, &PetWindow::setTouchEnabled);
    auto *eggs = new QCheckBox(tr("Special days, late nights and surprises"), dialog);
    eggs->setChecked(easterEggsEnabled()); eggs->setAccessibleName(tr("Easter eggs"));
    eggs->setToolTip(tr("Small surprises: a greeting on May 20 and on your birthday, extra yawns late at night, a\n"
                     "dance for turns finished on a Friday evening, a bigger celebration for a very long turn,\n"
                     "and a startled jump when an agent runs a destructive command. Some are left to be found."));
    layout->addRow(eggs);
    connect(eggs, &QCheckBox::toggled, this, &PetWindow::setEasterEggsEnabled);
    auto *birthdayRow = new QWidget(dialog); auto *birthdayLayout = new QHBoxLayout(birthdayRow);
    birthdayLayout->setContentsMargins(0, 0, 0, 0);
    auto *hasBirthday = new QCheckBox(tr("Celebrate on"), birthdayRow); hasBirthday->setAccessibleName(tr("Birthday"));
    auto *birthdayDate = new QDateEdit(birthdayRow); birthdayDate->setAccessibleName(tr("Birthday date"));
    // The year is never shown or kept; a leap year lets February 29 be picked.
    // Month names follow the pet's language, not the system's; Vietnamese puts the day first ("1 tháng 1").
    const bool vietnamese = i18n::installed() == i18n::Language::Vietnamese;
    birthdayDate->setLocale(QLocale(vietnamese ? QLocale::Vietnamese : QLocale::English));
    birthdayDate->setDisplayFormat(vietnamese ? "d MMMM" : "MMMM d"); birthdayDate->setDateRange(QDate(2000, 1, 1), QDate(2000, 12, 31));
    const auto saved = QDate::fromString("2000-" + birthday(), "yyyy-MM-dd");
    hasBirthday->setChecked(saved.isValid()); birthdayDate->setDate(saved.isValid() ? saved : QDate(2000, 1, 1));
    birthdayDate->setEnabled(saved.isValid());
    birthdayLayout->addWidget(hasBirthday); birthdayLayout->addWidget(birthdayDate, 1);
    layout->addRow(tr("Birthday"), birthdayRow);
    const auto applyBirthday = [this, hasBirthday, birthdayDate] {
        birthdayDate->setEnabled(hasBirthday->isChecked());
        setBirthday(hasBirthday->isChecked() ? birthdayDate->date().toString("MM-dd") : QString());
    };
    connect(hasBirthday, &QCheckBox::toggled, this, applyBirthday);
    connect(birthdayDate, &QDateEdit::dateChanged, this, applyBirthday);
    layout = settingsSection(petPage, tr("Pet packs"));
    layout->addRow(packControls(dialog, "pet", [this](const QString &kind, const QString &id) {
        packRemoved(kind, id);
    }));
    auto *openPets = new QPushButton(tr("Open pets &folder"), dialog);
    openPets->setObjectName("openPetsFolder");
    layout->addRow(openPets);
    connect(openPets, &QPushButton::clicked, this, [] {
        const auto folder = PetLibrary::shared().petFolder();
        QDir().mkpath(folder);
        QDesktopServices::openUrl(QUrl::fromLocalFile(folder));
    });

    layout = settingsSection(alertsPage, tr("Alerts"));
    auto *mute = new QCheckBox(tr("&Mute alert bubbles (badge stays visible)"), dialog); mute->setChecked(muted_); layout->addRow(mute);
    connect(mute, &QCheckBox::toggled, this, &PetWindow::setMuted);
    connect(muteAction_, &QAction::toggled, mute, &QCheckBox::setChecked);
    auto *sound = new QCheckBox(tr("Play a &sound for new alerts"), dialog); sound->setChecked(sound_); layout->addRow(sound);
    connect(sound, &QCheckBox::toggled, this, &PetWindow::setSound);
    auto *bubbles = new QComboBox(dialog);
    bubbles->addItems({tr("Needs attention"), tr("Attention and errors"), tr("Include finished turns")});
    bubbles->setCurrentIndex(bubbles_); bubbles->setAccessibleName(tr("Show alert bubbles"));
    layout->addRow(tr("Show &bubbles"), bubbles);
    connect(bubbles, &QComboBox::currentIndexChanged, this, &PetWindow::setBubbles);
    alertsPage->addRow(reminderSettings(dialog));
    auto *clockLayout = settingsSection(alertsPage, tr("Daily schedule"));
    clockLayout->parentWidget()->setObjectName("dailySchedule");
    const auto clockTime = [this, dialog, clockLayout](const QString &label, QTime ReminderSchedule::*field, const QString &name) {
        auto *time = new QTimeEdit(eggs_.reminderSchedule().*field, dialog);
        time->setDisplayFormat("HH:mm"); time->setAccessibleName(label); time->setObjectName(name);
        clockLayout->addRow(label, time);
        // Commit a complete edit: intermediate hour/minute values must not consume today's reminder.
        const auto applyTime = [this, time, field] {
            auto schedule = eggs_.reminderSchedule();
            if (schedule.*field == time->time()) return;
            schedule.*field = time->time();
            eggs_.setReminderSchedule(schedule); saveTimer_.start();
        };
        connect(time, &QTimeEdit::editingFinished, this, applyTime);
        connect(dialog, &QDialog::finished, this, applyTime);
    };
    clockTime(tr("Monday reminder"), &ReminderSchedule::monday, "mondayTime");
    clockTime(tr("Lunch reminder"), &ReminderSchedule::lunch, "lunchTime");
    clockTime(tr("Go-home reminder"), &ReminderSchedule::leaveWork, "leaveWorkTime");
    clockTime(tr("Sleep reminder"), &ReminderSchedule::sleep, "sleepTime");
    auto *recap = new QCheckBox(tr("Add the recap to the &go-home reminder"), dialog);
    recap->setChecked(recapEnabled_); recap->setAccessibleName(tr("Daily recap"));
    recap->setToolTip(tr("At the go-home reminder time on weekdays the pet sums up the day's agent work: finished turns, projects,\n"
                      "errors, approvals that waited and the longest run. On Fridays it adds the last 7 days, and on the\n"
                      "month's last weekday the month so far. Needs easter eggs on. Recap in the menu shows them any time."));
    clockLayout->addRow(recap);
    clockLayout->addRow(settingsNote(tr("These reminders and the daily recap need Special days, late nights and surprises turned on in Pet."), dialog));
    connect(recap, &QCheckBox::toggled, this, &PetWindow::setRecapEnabled);
    auto *clockInLayout = settingsSection(alertsPage, tr("Clock-in"));
    auto *clockIn = new QCheckBox(tr("Remind me to &clock in"), dialog);
    clockIn->setObjectName("clockInReminder");
    clockIn->setChecked(clockInReminder_);
    clockIn->setToolTip(tr("Shows a reminder when Agent Pet is running. Enable Start Agent Pet at login to get it when you sign in."));
    clockInLayout->addRow(clockIn);
    // The days it asks on, Monday first: one toggle each.
    auto *days = new QWidget(dialog);
    days->setObjectName("clockInDays");
    auto *dayRow = new QHBoxLayout(days);
    dayRow->setContentsMargins(0, 0, 0, 0); dayRow->setSpacing(4);
    const QString shortDays[] = {tr("Mon"), tr("Tue"), tr("Wed"), tr("Thu"), tr("Fri"), tr("Sat"), tr("Sun")};
    const QString longDays[] = {tr("Monday"), tr("Tuesday"), tr("Wednesday"), tr("Thursday"), tr("Friday"), tr("Saturday"), tr("Sunday")};
    QVector<QCheckBox *> dayBoxes;
    for (int day = 0; day < 7; ++day) {
        auto *box = new QCheckBox(shortDays[day], days);
        box->setObjectName(QString("clockInDay%1").arg(day + 1));
        box->setAccessibleName(longDays[day]);
        box->setChecked((clockInDays_ >> day) & 1);
        dayRow->addWidget(box);
        dayBoxes.append(box);
    }
    dayRow->addStretch();
    clockInLayout->addRow(tr("Days"), days);
    for (auto *box : dayBoxes)
        connect(box, &QCheckBox::toggled, this, [this, dayBoxes] {
            int chosen = 0;
            for (int day = 0; day < 7; ++day) if (dayBoxes[day]->isChecked()) chosen |= 1 << day;
            setClockInDays(chosen);
        });
    days->setEnabled(clockInReminder_);
    connect(clockIn, &QCheckBox::toggled, this, [this, days](bool enabled) {
        clockInReminder_ = enabled;
        days->setEnabled(enabled);
        savePreferences();
    });
    // The page the reminder's Clock in button, and the menu, open. An address typed without a scheme gets one.
    auto *clockInPage = new QLineEdit(clockInUrl_, dialog);
    clockInPage->setObjectName("clockInUrl");
    clockInPage->setPlaceholderText(tr("https://… (optional)"));
    clockInPage->setAccessibleName(tr("Clock-in page"));
    clockInPage->setMaxLength(Preferences::maxClockInUrl);
    clockInPage->setClearButtonEnabled(true);
    clockInLayout->addRow(tr("&Page"), clockInPage);
    auto *clockInPageNote = settingsNote(tr("With a page, the reminder's Clock in button opens it in your browser, and so does "
                                            "Open clock-in page in the pet's menu."), dialog);
    clockInLayout->addRow(clockInPageNote);
    auto *clockInPageError = settingsNote({}, dialog);
    clockInPageError->setObjectName("clockInUrlError");
    clockInPageError->hide();
    clockInLayout->addRow(clockInPageError);
    const auto applyClockInPage = [this, clockInPage, clockInPageError] {
        const auto typed = clockInPage->text().trimmed();
        QString url;
        if (!typed.isEmpty()) {
            const auto parsed = QUrl::fromUserInput(typed);
            url = parsed.isValid() ? parsed.toString(QUrl::FullyEncoded) : typed;
        }
        if (!setClockInUrl(url)) {
            clockInPageError->setText(tr("Enter a web address starting with https:// or http://."));
            clockInPageError->show();
            return;
        }
        clockInPageError->hide();
        if (clockInPage->text() != url) clockInPage->setText(url);
    };
    connect(clockInPage, &QLineEdit::editingFinished, this, applyClockInPage);
    connect(dialog, &QDialog::finished, this, applyClockInPage);
    auto *loginShortcut = new QPushButton(tr("Start Agent Pet at login…"), dialog);
    loginShortcut->setAutoDefault(false);
    clockInLayout->addRow(loginShortcut);

    agentsPage->addRow(integrationSettings(dialog));
    agentsPage->addRow(conversationSettings(dialog));
    auto *pluginList = new PluginList(library.plugins(), plugins_, library.active(), library.pluginFolder(), dialog,
                                      [this](const QStringList &ids) {
        if (!setPlugins(ids)) return false;
        pluginsChosen();
        return true;
    });
    pluginList->setObjectName("settingsPluginPacks");
    pluginList->layout()->setContentsMargins(14, 12, 14, 12);
    pluginsPage->addRow(pluginList);
    pluginsPage->addRow(packControls(dialog, "plugin", [this](const QString &kind, const QString &id) {
        packRemoved(kind, id);
    }));

    layout = settingsSection(generalPage, tr("Interface"));
    // Each language is named in itself, so it can be found whatever the current one is.
    auto *language = new QComboBox(dialog); language->setAccessibleName(tr("Language"));
    language->setObjectName("settingsLanguage");
    language->addItem(tr("Automatic (system)"), "auto");
    language->addItem("English", "en");
    language->addItem("Tiếng Việt", "vi");
    language->setCurrentIndex(qMax(0, language->findData(language_)));
    layout->addRow(tr("&Language"), language);
    connect(language, &QComboBox::currentIndexChanged, this, [this, language] { setLanguage(language->currentData().toString()); });
    auto *startup = startupSettings(dialog);
    generalPage->addRow(startup);
    connect(loginShortcut, &QPushButton::clicked, dialog, [pages, startup] {
        pages->navigation()->setCurrentRow(pages->navigation()->count() - 1);
        startup->findChild<QCheckBox *>("startAtLogin")->setFocus();
    });
    if (updates_) {
        auto *updatesButton = new QPushButton(updates_->indicator(), dialog);
        updatesButton->setAutoDefault(false);
        generalPage->addRow(updatesButton);
        connect(updatesButton, &QPushButton::clicked, this, [this] { updates_->showSettings(this); });
        connect(updates_, &updates::Controller::changed, updatesButton, [this, updatesButton] { updatesButton->setText(updates_->indicator()); });
    }

    auto *status = settingsNote({}, dialog);
    status->setTextInteractionFlags(Qt::TextSelectableByMouse);
    const auto updateStatus = [this, status] {
        status->setText(store_.error().isEmpty() ? tr("Changes save automatically.")
                                               : store_.error() + "\n" + store_.path());
    };
    // Changes read only at startup wait here, with a button to apply them; closing Settings asks once more.
    auto *waiting = new QFrame(dialog); waiting->setObjectName("restartBar");
    waiting->setFrameShape(QFrame::StyledPanel);
    auto *waitingLayout = new QHBoxLayout(waiting);
    auto *waitingText = new QLabel(waiting); waitingText->setWordWrap(true); waitingText->setTextFormat(Qt::PlainText);
    auto *restartNow = new QPushButton(tr("&Restart now"), waiting); restartNow->setObjectName("restartNow");
    waitingLayout->addWidget(waitingText, 1); waitingLayout->addWidget(restartNow);
    const auto updateWaiting = [this, waiting, waitingText, restartNow] {
        const auto text = pendingRestartText(restart::pending());
        waitingText->setText(text); waiting->setVisible(!text.isEmpty()); restartNow->setVisible(restart::available());
    };
    updateWaiting(); outer->addWidget(waiting);
    connect(&restart::tracker(), &restart::Tracker::changed, waiting, updateWaiting);
    connect(restartNow, &QPushButton::clicked, this, [] { restart::now(); });
    // A rebuild (a language change) clears the slot before closing, and quitting closes it too: neither asks.
    connect(dialog, &QDialog::finished, this, [this, dialog] {
        if (settingsDialog_ == dialog) QTimer::singleShot(0, this, &PetWindow::promptRestart);
    });
    auto *rule = new QFrame(dialog);
    rule->setObjectName("settingsDivider");
    rule->setFixedHeight(1);
    outer->addWidget(rule);
    auto *footer = new QHBoxLayout;
    updateStatus();
    footer->addWidget(status, 1);
    auto *statusTimer = new QTimer(dialog); statusTimer->setInterval(1000);
    connect(statusTimer, &QTimer::timeout, dialog, updateStatus); statusTimer->start();
    auto *buttons = new QDialogButtonBox(dialog);
    auto *close = new QPushButton(tr("Close"), buttons);
    close->setObjectName("settingsClose");
    buttons->addButton(close, QDialogButtonBox::RejectRole);
    connect(buttons, &QDialogButtonBox::rejected, dialog, &QDialog::close);
    footer->addWidget(buttons);
    outer->addLayout(footer);

    pages->navigation()->setCurrentRow(0);
    pages->navigation()->setFocus();
    const auto available = screen()->availableGeometry().size();
    dialog->resize(qMin(740, available.width() - 32), qMin(620, available.height() - 64));
    dialog->show();
}
void PetWindow::showSettingsTab(int tab) {
    showSettings();
    auto *navigation = settingsDialog_->findChild<QListWidget *>("settingsNavigation");
    if (tab >= 0 && tab < navigation->count()) navigation->setCurrentRow(tab);
}
QWidget *PetWindow::reminderSettings(QWidget *parent) {
    auto *box = new QGroupBox(tr("Reminders"), parent); box->setObjectName("reminders");
    box->setProperty("settingsCard", true);
    box->setToolTip(tr("While you are active (agent activity or moving the pointer), the pet now and then reminds you\n"
                    "to rest your eyes, drink some water and take a movement break. It waits while an alert or approval is waiting, while\n"
                    "alerts are muted and from 22:00 to 06:00. Five minutes away counts as a break and starts the timers over.\n"
                    "A reminder has Done, Later (asks again in 10 minutes) and Skip today; one you ignore asks again after a while.\n"
                    "Snooze (right-click menu) silences reminders and alerts for a while."));
    auto *layout = new QFormLayout(box);
    const auto choices = [box](const auto &minutes, int current, const QString &name) {
        auto *combo = new QComboBox(box); combo->setAccessibleName(name);
        for (const int value : minutes) combo->addItem(value ? tr("Every %1 minutes").arg(value) : tr("Off"), value);
        combo->setCurrentIndex(qMax(0, combo->findData(current)));
        return combo;
    };
    auto *eyes = choices(Wellness::eyeChoices, wellness_.eyeMinutes(), tr("Eye break reminder"));
    eyes->setToolTip(tr("The 20-20-20 rule: look at something about 20 feet (6 m) away for 20 seconds."));
    layout->addRow(tr("E&ye break"), eyes);
    connect(eyes, &QComboBox::currentIndexChanged, this, [this, eyes] { setEyeMinutes(eyes->currentData().toInt()); });
    auto *water = choices(Wellness::waterChoices, wellness_.waterMinutes(), tr("Water reminder"));
    layout->addRow(tr("W&ater"), water);
    connect(water, &QComboBox::currentIndexChanged, this, [this, water] { setWaterMinutes(water->currentData().toInt()); });
    auto *movement = choices(Wellness::movementChoices, wellness_.movementMinutes(), tr("Movement break reminder"));
    movement->setToolTip(tr("Break Buddy: take a 60-second movement break while the pet exercises with you.\n"
                           "You can also start one from the right-click menu. Click the countdown to end it early."));
    layout->addRow(tr("&Movement break"), movement);
    connect(movement, &QComboBox::currentIndexChanged, this, [this, movement] { setMovementMinutes(movement->currentData().toInt()); });
    auto *tasks = new QCheckBox(tr("Remind me when tas&ks are due"), box);
    tasks->setObjectName("todoReminders"); tasks->setChecked(todoReminders_);
    tasks->setToolTip(tr("A task with a time in the todo list asks then, and the day's first activity says what is due today."));
    layout->addRow(tasks);
    connect(tasks, &QCheckBox::toggled, this, &PetWindow::setTodoReminders);
    return box;
}
QWidget *PetWindow::startupSettings(QWidget *parent) {
    refreshStartup();
    auto *box = new QGroupBox(tr("Startup"), parent); box->setObjectName("startup");
    box->setProperty("settingsCard", true);
    auto *layout = new QFormLayout(box);
    layout->setRowWrapPolicy(QFormLayout::WrapLongRows);
    auto *autostart = new QCheckBox(tr("&Autostart on agent session start"), box);
    autostart->setChecked(autostart_);
    autostart->setToolTip(tr("When a connected agent starts a session and no pet is running, its hook launches the pet.\n"
                          "Needs a graphical session; SSH and container sessions do not start it."));
    layout->addRow(autostart);
    connect(autostart, &QCheckBox::toggled, this, &PetWindow::setAutostart);
    auto *login = new QCheckBox(tr("Start Agent Pet at &login"), box);
    login->setObjectName("startAtLogin");
    login->setChecked(loginStartEnabled());
    login->setToolTip(tr("Starts the pet whenever you log in to your desktop, even before an agent session."));
    layout->addRow(login);
    auto *loginError = settingsNote({}, box);
    loginError->hide();
    layout->addRow(loginError);
    connect(login, &QCheckBox::toggled, this, [login, loginError](bool enabled) {
        QString error;
        if (setLoginStart(enabled, QCoreApplication::applicationFilePath(), &error)) {
            loginError->hide();
            return;
        }
        QSignalBlocker blocker(login); login->setChecked(!enabled);
        loginError->setText(tr("Cannot change start at login: %1").arg(error));
        loginError->show();
    });
    auto *idle = new QComboBox(box); idle->setAccessibleName(tr("When no sessions remain"));
    idle->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
    idle->setMinimumContentsLength(23);
    idle->addItem(tr("Keep the pet running"), int(IdlePolicy::Keep));
    idle->addItem(tr("Hide the pet (tray icon stays)"), int(IdlePolicy::Hide));
    idle->addItem(tr("Quit Agent Pet"), int(IdlePolicy::Quit));
    if (auto *model = qobject_cast<QStandardItemModel *>(idle->model()); model && !presence_.canHide()) {
        model->item(1)->setEnabled(false); // Without a tray nothing could show it again; it keeps running.
        model->item(1)->setToolTip(tr("Needs a system tray"));
    }
    idle->setCurrentIndex(qMax(0, idle->findData(int(whenIdle()))));
    layout->addRow(tr("When no sessions &remain"), idle);
    connect(idle, &QComboBox::currentIndexChanged, this, [this, idle] { setWhenIdle(IdlePolicy(idle->currentData().toInt())); });
    auto *note = new QLabel(tr("Applies two minutes after the last session ends; a new session cancels it. "
                            "A pet hidden this way returns with the next session."), box);
    note->setWordWrap(true); layout->addRow(note);
    return box;
}
QString PetWindow::heardNote(qint64 heard, qint64 now) {
    if (heard <= 0) return tr("No events received since Agent Pet started. If you just enabled it, restart the client.");
    const qint64 minutes = qMax<qint64>(0, now - heard) / 60000;
    if (minutes < 1) return tr("Last event received just now.");
    if (minutes < 60) return minutes == 1 ? tr("Last event received 1 minute ago.") : tr("Last event received %1 minutes ago.").arg(minutes);
    const qint64 hours = minutes / 60;
    return hours == 1 ? tr("Last event received 1 hour ago.") : tr("Last event received %1 hours ago.").arg(hours);
}
QWidget *PetWindow::integrationSettings(QWidget *parent) {
    auto *box = new QGroupBox(tr("Agent integrations"), parent); box->setObjectName("integrations");
    box->setProperty("settingsCard", true);
    auto *layout = new QFormLayout(box);
    layout->setRowWrapPolicy(QFormLayout::WrapLongRows);
    for (const auto &entry : providers()) {
        const auto provider = entry.id;
        auto *row = new QWidget(box);
        auto *rowLayout = new QVBoxLayout(row);
        rowLayout->setContentsMargins(0, 0, 0, 0);
        auto *summary = new QHBoxLayout;
        auto *status = settingsNote({}, row);
        auto *toggle = new QPushButton(row);
        summary->addWidget(status, 1);
        summary->addWidget(toggle);
        rowLayout->addLayout(summary);
        // When this run last heard from the client: shows whether the hooks reach the pet after enabling.
        auto *heard = settingsNote({}, row); heard->setObjectName("heard"); heard->hide();
        rowLayout->addWidget(heard);
        auto *details = settingsNote({}, row);
        details->setTextInteractionFlags(Qt::TextSelectableByMouse | Qt::TextSelectableByKeyboard);
        details->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
        rowLayout->addWidget(settingsDisclosure(tr("Details"), details, row));
        const auto showHeard = [this, provider, heard] {
            if (!heard->isHidden()) heard->setText(heardNote(lastHeard(provider), QDateTime::currentMSecsSinceEpoch()));
        };
        auto *tick = new QTimer(row); tick->setInterval(30 * 1000);
        connect(tick, &QTimer::timeout, row, showHeard); tick->start();
        // OpenCode loads a copy of the plugin from each workspace too; the projects it reported are where to look.
        const auto options = [this, provider] {
            IntegrationOptions options;
            if (heardProjects) options.workspaces = heardProjects(provider);
            return options;
        };
        const auto refresh = [this, provider, name = entry.name, status, toggle, details, heard, showHeard, options] {
            QJsonObject report; QString error;
            if (!runIntegration("inspect", provider, {}, QCoreApplication::applicationFilePath(), report, error, options())) {
                status->setText(error);
                details->setText(integrationConfigPath(provider));
                toggle->setEnabled(false);
                heard->hide();
                return;
            }
            const int owned = report["owned_handlers"].toInt(), expected = report["expected_handlers"].toInt();
            heard->setVisible(owned > 0 && lastHeard);
            showHeard();
            QString text = owned == expected ? tr("Enabled") : owned == 0 ? tr("Not enabled") : tr("Partial (%1 of %2 hooks)").arg(owned).arg(expected);
            if (report.contains("warning")) text += " · " + report["warning"].toString();
            status->setText(text);
            const auto setup = report["setup"].toString();
            details->setText(setup.isEmpty() ? report["config"].toString() : report["config"].toString() + "\n" + setup);
            // A partial install, such as one from before a hook was added, is completed rather than removed.
            toggle->setText(owned == expected ? tr("Disable") : owned ? tr("Update") : tr("Enable")); toggle->setEnabled(true);
            toggle->setAccessibleName(tr("%1 (%2)").arg(toggle->text(), name));
            toggle->setProperty("enable", owned != expected);
        };
        refresh();
        connect(toggle, &QPushButton::clicked, box, [this, provider, toggle, refresh, options] {
            const bool enable = toggle->property("enable").toBool();
            const auto executable = QCoreApplication::applicationFilePath();
            const auto question = enable
                ? tr("Add Agent Pet hooks to %1?\n\nHook command: %2\nOther settings and hooks are preserved. "
                          "Register from a permanent install location, then restart the client.").arg(integrationConfigPath(provider), hookExecutable(executable))
                : tr("Remove only Agent Pet hooks from %1?").arg(integrationConfigPath(provider));
            // Own buttons: Qt has no Vietnamese for its standard Yes and No.
            QMessageBox ask(QMessageBox::Question, tr("Agent integrations"), question, QMessageBox::NoButton, this);
            auto *confirm = ask.addButton(enable ? tr("Add hooks") : tr("Remove hooks"), QMessageBox::AcceptRole);
            ask.addButton(tr("Cancel"), QMessageBox::RejectRole);
            if (ask.exec(), ask.clickedButton() != confirm) return;
            QJsonObject report; QString error;
            if (!runIntegration(enable ? "enable" : "disable", provider, {}, executable, report, error, options()))
                warn(this, tr("Agent integrations"), error);
            refresh();
        });
        layout->addRow(entry.name, row);
    }
    auto *coverage = new QLabel(tr("Covers sessions on this machine that send events after setup. Restart the client "
                                "after enabling; silent, remote and container sessions are not discovered. "
                                "Reply to requests in the agent's own terminal or editor."), box);
    coverage->setWordWrap(true); layout->addRow(coverage);
    return box;
}
QWidget *PetWindow::conversationSettings(QWidget *parent) {
    auto *box = new QGroupBox(tr("Agent conversations (Beta)"), parent); box->setObjectName("conversations");
    box->setProperty("settingsCard", true);
    auto *layout = new QFormLayout(box);
    auto *enabled = new QCheckBox(tr("Answer agent &questions and send follow-ups from the pet"), box);
    enabled->setChecked(agentConversations_); enabled->setAccessibleName(tr("Agent conversations (Beta)"));
    enabled->setToolTip(tr("Shares the text of agent messages and questions with the pet, on this machine only.\n"
                        "Off, no conversation socket exists and nothing but status leaves the agent."));
    layout->addRow(enabled);
    auto *beta = new QLabel(tr("Beta: session detection and message history may be incomplete. Check the agent for the full conversation."), box);
    beta->setWordWrap(true); layout->addRow(beta);
    connect(enabled, &QCheckBox::toggled, this, &PetWindow::setAgentConversations);
    auto *hide = new QCheckBox(tr("&Hide message previews"), box);
    hide->setChecked(hideMessagePreviews_);
    hide->setToolTip(tr("Previews normally show the start of the agent's message. With this on they show only who and what kind, never the agent's words."));
    layout->addRow(hide);
    connect(hide, &QCheckBox::toggled, this, &PetWindow::setHideMessagePreviews);
#ifdef Q_OS_WIN
    auto *note = new QLabel(tr("OpenCode connects on its own while this is on (it needs Node 20 or newer). "
                            "Codex and Claude Code conversations are not available on Windows."), box);
#else
    auto *note = new QLabel(tr("OpenCode and Codex connect on their own while this is on (they need Node 20 or newer). "
                            "Claude Code needs its conversation hooks, below; restart Claude Code after changing them."), box);
#endif
    note->setWordWrap(true); layout->addRow(note);
#ifndef Q_OS_WIN
    auto *row = new QWidget(box); auto *rowLayout = new QHBoxLayout(row); rowLayout->setContentsMargins(0, 0, 0, 0);
    auto *status = new QLabel(row); status->setWordWrap(true); status->setTextInteractionFlags(Qt::TextSelectableByMouse);
    auto *toggle = new QPushButton(row);
    rowLayout->addWidget(status, 1); rowLayout->addWidget(toggle);
    IntegrationOptions options; options.interactions = true;
    const auto refresh = [status, toggle, options] {
        QJsonObject report; QString error;
        if (!runIntegration("inspect", "claude", {}, QCoreApplication::applicationFilePath(), report, error, options)) {
            status->setText(error); toggle->setEnabled(false); return;
        }
        const int owned = report["owned_handlers"].toInt(), expected = report["expected_handlers"].toInt();
        status->setText((owned == expected ? tr("Enabled") : owned == 0 ? tr("Not enabled") : tr("Partial (%1 of %2 hooks)").arg(owned).arg(expected))
                        + "\n" + report["config"].toString());
        toggle->setText(owned == expected ? tr("Disable") : owned ? tr("Update") : tr("Enable")); toggle->setEnabled(true);
        toggle->setProperty("enable", owned != expected);
    };
    refresh();
    connect(toggle, &QPushButton::clicked, box, [this, toggle, refresh, options] {
        const bool enable = toggle->property("enable").toBool();
        const auto executable = QCoreApplication::applicationFilePath();
        const auto question = enable
            ? tr("Add Agent Pet conversation hooks to %1?\n\nWhile a question waits for the pet the terminal shows no dialog; "
                 "after %2 seconds it opens as usual. Other settings and hooks are preserved. Restart Claude Code afterwards.")
                  .arg(integrationConfigPath("claude")).arg(options.questionWait)
            : tr("Remove only Agent Pet conversation hooks from %1?").arg(integrationConfigPath("claude"));
        QMessageBox ask(QMessageBox::Question, tr("Agent conversations (Beta)"), question, QMessageBox::NoButton, this);
        auto *confirm = ask.addButton(enable ? tr("Add hooks") : tr("Remove hooks"), QMessageBox::AcceptRole);
        ask.addButton(tr("Cancel"), QMessageBox::RejectRole);
        if (ask.exec(), ask.clickedButton() != confirm) return;
        QJsonObject report; QString error;
        if (!runIntegration(enable ? "enable" : "disable", "claude", {}, executable, report, error, options))
            warn(this, tr("Agent conversations (Beta)"), error);
        refresh();
    });
    layout->addRow(tr("Claude Code hooks"), row);
#endif
    return box;
}
void PetWindow::showAbout() {
    if (aboutDialog_) { aboutDialog_->show(); aboutDialog_->raise(); return; }
    auto *dialog = new QDialog(this); aboutDialog_ = dialog; dialog->setAttribute(Qt::WA_DeleteOnClose);
    dialog->setWindowTitle(tr("About Agent Pet — artwork and terms")); dialog->resize(560, 440);
    auto *layout = new QVBoxLayout(dialog);
    // The running pet's credit and terms; the application's notices are the same for every pet.
    const auto &library = PetLibrary::shared();
    const auto artwork = library.info(library.active());
    QString credit = tr("<b>Agent Pet %1</b> (revision %2, Qt %3)<br>Application code: Apache License 2.0.")
                         .arg(QString(AGENT_PET_VERSION).toHtmlEscaped(), QString(AGENT_PET_REVISION).toHtmlEscaped(), qVersion());
    credit += "<br>" + tr("Qt is used under LGPLv3. You may modify and replace its libraries; license texts and instructions are below.");
    if (!artwork.id.isEmpty() && artwork.url.isEmpty())
        credit += " " + tr("Artwork: %1, under its own terms below.").arg(artwork.author.toHtmlEscaped());
    else if (!artwork.id.isEmpty())
        credit += " " + tr("Artwork: %1, via %2, under its own terms below.")
                            .arg(artwork.author.toHtmlEscaped(), QString("<a href=\"%1\">%2</a>")
                                 .arg(artwork.url.toHtmlEscaped(), artwork.url.mid(8).toHtmlEscaped()));
    auto *credits = new QLabel(credit, dialog);
    credits->setOpenExternalLinks(true); credits->setTextInteractionFlags(Qt::TextBrowserInteraction); layout->addWidget(credits);
    auto *terms = new QTextBrowser(dialog); terms->setAccessibleName(tr("Artwork terms and third-party notices"));
    auto read = [](const QString &path) {
        QFile file(path);
        return file.open(QIODevice::ReadOnly) ? QString::fromUtf8(file.readAll()) + "\n\n" : QString();
    };
    auto artworkTerms = library.terms(artwork) + "\n\n";
    if (artworkTerms.trimmed().isEmpty()) artworkTerms.clear();
    if (artworkTerms.isEmpty()) artworkTerms = tr("Artwork terms unavailable.") + "\n\n";
    terms->setPlainText(read(":/licenses/QT-NOTICE.txt") + read(":/NOTICE")
                        + read(":/THIRD_PARTY_NOTICES.md") + artworkTerms + read(":/LICENSE")
                        + read(":/licenses/LGPL-3.0.txt") + read(":/licenses/GPL-3.0.txt"));
    layout->addWidget(terms);
    auto *petTerms = new QComboBox(dialog);
    petTerms->setObjectName("petTerms");
    for (const auto &installed : library.pets())
        if (installed.error.isEmpty()) petTerms->addItem(installed.name, installed.id);
    petTerms->setAccessibleName(tr("Pet artwork terms"));
    petTerms->setCurrentIndex(petTerms->findData(library.active()));
    connect(petTerms, &QComboBox::currentIndexChanged, dialog, [petTerms, terms, &library, read](int) {
        const auto pet = library.info(petTerms->currentData().toString());
        auto text = library.terms(pet);
        if (text.isEmpty()) text = tr("Artwork terms unavailable.");
        terms->setPlainText(read(":/licenses/QT-NOTICE.txt") + read(":/NOTICE") + read(":/THIRD_PARTY_NOTICES.md")
                           + pet.name + " — " + pet.author + "\n" + pet.license + "\n\n" + text + "\n\n" + read(":/LICENSE")
                           + read(":/licenses/LGPL-3.0.txt") + read(":/licenses/GPL-3.0.txt"));
    });
    layout->addWidget(petTerms);
    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Close, dialog);
    buttons->button(QDialogButtonBox::Close)->setText(tr("Close"));
    connect(buttons, &QDialogButtonBox::rejected, dialog, &QDialog::close); layout->addWidget(buttons); dialog->show();
}
void PetWindow::showPreview() {
    if (previewDialog_) { previewDialog_->show(); previewDialog_->raise(); return; }
    auto *dialog = new QDialog(this); previewDialog_ = dialog;
    dialog->setAttribute(Qt::WA_DeleteOnClose); dialog->setWindowTitle(tr("Animation preview")); dialog->resize(540, 420);
    auto *layout = new QVBoxLayout(dialog);
    auto *states = new QComboBox(dialog); states->addItems(player_.states()); states->setCurrentText(player_.state());
    states->setAccessibleName(tr("Animation state")); layout->addWidget(states);
    auto *interrupt = new QCheckBox(tr("Interrupt immediately (skip outgoing end)"), dialog); layout->addWidget(interrupt);
    auto *play = new QPushButton(tr("&Play selected state"), dialog); layout->addWidget(play);
    connect(play, &QPushButton::clicked, dialog, [this, states, interrupt] { player_.select(states->currentText(), interrupt->isChecked()); });
    auto *pause = new QCheckBox(tr("&Pause"), dialog); pause->setChecked(player_.paused()); layout->addWidget(pause);
    connect(pause, &QCheckBox::toggled, &player_, &Player::setPaused);
    auto *step = new QPushButton(tr("Step one &frame"), dialog); layout->addWidget(step);
    connect(step, &QPushButton::clicked, dialog, [this, pause] { pause->setChecked(true); player_.advance(); });
    auto *detail = new QLabel(dialog); detail->setWordWrap(true); detail->setTextInteractionFlags(Qt::TextSelectableByMouse); layout->addWidget(detail);
    auto *log = new QPlainTextEdit(dialog); log->setReadOnly(true); log->setMaximumBlockCount(100); log->setAccessibleName(tr("Transition history")); layout->addWidget(log);
    const auto refresh = [this, detail, log] {
        const QString transition = player_.state() + " / " + player_.phase() + " / " + player_.sequence();
        if (log->property("transition").toString() != transition) { log->appendPlainText(transition); log->setProperty("transition", transition); }
        detail->setText(QString("%1\nRequested: %2 · frame %3/%4 · %5 ms\nCache: %6 / %7 KiB\n%8") // Developer detail: English.
            .arg(transition, player_.requestedState()).arg(player_.frameIndex() + 1).arg(player_.frameCount())
            .arg(player_.frameDuration()).arg(player_.cacheKiB()).arg(Player::cacheLimitKiB).arg(player_.error()));
    };
    connect(&player_, &Player::changed, dialog, refresh);
    connect(&player_, &Player::failed, dialog, [refresh](const QString &) { refresh(); });
    connect(dialog, &QDialog::finished, this, [this] { player_.setPaused(false); });
    refresh(); dialog->show();
}
}
