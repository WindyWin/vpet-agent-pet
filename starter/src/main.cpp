#include "updates/controller.h"
#include "packs/updater.h"
#include <QSaveFile>
#include <QLockFile>
#include <QDir>
#include "packs/installer.h"
#include <QSslSocket>
#include <QRegularExpression>
#include "animation/pet_library.h"
#include "desktop/conversations.h"
#include "desktop/monitor.h"
#include "desktop/todos.h"
#include "interactions/bridge_launcher.h"
#include "interactions/host.h"
#include "platform/contracts/interaction_transport.h"
#include "quota/service.h"
#include "ipc/autostart.h"
#include "ipc/local.h"
#include "platform/native.h"
#include "platform/headless.h"
#include "providers/claude_bridge.h"
#include "providers/integrations.h"
#include "i18n/language.h"
#include "settings/preferences.h"
#include "desktop/restart.h"
#include "version.h"
#include <QApplication>
#include <QCommandLineParser>
#include <QDateTime>
#include <QDebug>
#include <QElapsedTimer>
#include <QScopeGuard>
#include <QThread>
#include <QTimer>
#include <exception>
#include <cstdio>
#include <memory>

// An autostarted pet that lost the single-instance race hands its event to the
// winner. The winner holds the lock just before binding, so retry briefly.
static void forwardLaunchEvent(const QByteArray &data) {
    QElapsedTimer elapsed; elapsed.start();
    QString error;
    while (!pet::sendEvent(data, error) && elapsed.elapsed() < 2000) QThread::msleep(50);
}

int main(int argc, char **argv) {
    if (argc == 2 && QString::fromLocal8Bit(argv[1]) == "--check-update-runtime") {
        QCoreApplication app(argc, argv);
        const bool available = QSslSocket::supportsSsl();
        std::printf("Update HTTPS runtime: %s\n", available ? "available" : "unavailable");
        return available ? 0 : 1;
    }
    // Answer without a display so install scripts can report versions headlessly.
    if (argc == 2 && QString::fromLocal8Bit(argv[1]) == "--version") {
        std::printf("agent-pet %s (%s)\n", AGENT_PET_VERSION, AGENT_PET_REVISION);
        return 0;
    }
    if (argc > 1 && (QString::fromLocal8Bit(argv[1]) == "import" || QString::fromLocal8Bit(argv[1]) == "remove")) {
        QCoreApplication app(argc, argv); app.setApplicationName("agent-pet");
        return pet::packs::command(app.arguments());
    }
    if (argc > 1 && QString::fromLocal8Bit(argv[1]) == "validate-pack") {
        QCoreApplication app(argc, argv); app.setApplicationName("agent-pet");
        QJsonObject metadata; QString terms, error;
        if (argc != 3 || !pet::packs::validate(QString::fromLocal8Bit(argv[2]), metadata, terms, error)) {
            std::fprintf(stderr, "%s\n", qPrintable(error)); return 1;
        }
        std::puts("Pack is valid."); return 0;
    }
    if (argc > 1 && QString::fromLocal8Bit(argv[1]) == "integration") {
        QCoreApplication app(argc, argv);
        return pet::integrationCommand(app.arguments());
    }
    if (argc > 1 && QString::fromLocal8Bit(argv[1]) == "claude-interact") {
        QCoreApplication app(argc, argv); // The opt-in Claude Code interaction hooks: silent, and 0 unless waking a session.
        app.setApplicationName("agent-pet");
        return pet::claude::interactCommand(app.arguments());
    }
    if (argc > 1 && QString::fromLocal8Bit(argv[1]) == "autostart") {
        QCoreApplication app(argc, argv);
        app.setApplicationName("agent-pet"); // Selects the preferences directory.
        return pet::autostartCommand(app.arguments());
    }
    if (argc > 1 && QString::fromLocal8Bit(argv[1]) == "todo") {
        QCoreApplication app(argc, argv);
        app.setApplicationName("agent-pet"); // Selects the data folder the lists are in.
        return pet::todoCommand(app.arguments());
    }
    if (argc > 1 && (QString::fromLocal8Bit(argv[1]) == "hook" || QString::fromLocal8Bit(argv[1]) == "emit")) {
        // Hooks run inside agent clients and must stay silent; Qt diagnostics
        // (for example the non-UTF-8 locale warning) would leak into them.
        if (QString::fromLocal8Bit(argv[1]) == "hook")
            qInstallMessageHandler([](QtMsgType, const QMessageLogContext &, const QString &) {});
        QCoreApplication app(argc, argv);
        app.setApplicationName("agent-pet");
        return pet::eventCommand(app.arguments());
    }
    {
        QCoreApplication startup(argc, argv); startup.setApplicationName("agent-pet");
        if (pet::updates::prepareStartup(startup.arguments())) return 0;
    }
    pet::platform::bootstrapGui();
    QApplication app(argc, argv);
    pet::platform::restoreGuiEnvironment();
    app.setQuitOnLastWindowClosed(false);
    app.setApplicationName("agent-pet");
    app.setApplicationVersion(AGENT_PET_VERSION);
    QCommandLineParser parser;
    parser.setApplicationDescription("Agent Pet animation and desktop controls");
    parser.addHelpOption();
    parser.addVersionOption();
    parser.addOption({"state", "Initial animation state (default: the pet's own start animation)", "state"});
    parser.addOption({"pet", "Pet to show for this run, by id (default: the one chosen in Settings)", "id"});
    parser.addOption({"interactions", "Answer agent questions and send follow-ups from the pet (also the agent_conversations preference)"});
    parser.addOption({"preview", "Open the developer animation preview"});
    parser.addOption({"settings", "Open desktop settings"});
    parser.addOption({"no-persist", "Do not read or write preferences (testing)"});
    parser.addOption({"smoke-test", "Exercise playback, input recovery and shutdown; exit after about 20 seconds"});
    // Used by `agent-pet hook` when autostart is enabled; not meant to be typed.
    parser.addOption({"autostarted", "Launched by an agent hook: exit silently if a pet is already running"});
    parser.addOption({"launch-event", "Normalized event to apply once listening", "json"});
    parser.addOption({"update-health", "Internal update startup acknowledgement", "token"});
    parser.addOption({"settings-tab", "Internal: open settings on this tab after a restart", "index"});
    parser.addOption({"restarted", "Internal: the changes a restart applied", "reasons"});
    parser.process(app);
    const bool autostarted = parser.isSet("autostarted");
    // The launch event is validated like any datagram; an invalid one is dropped.
    const auto launchData = parser.value("launch-event").toUtf8();
    pet::Event launchEvent; QString launchError;
    int exitCode = 0;
    bool relaunch = false; // Set when a change that applies only at startup asked for a restart (desktop/restart.h).
    QStringList relaunchArguments;
    const bool hasLaunchEvent = parser.isSet("launch-event") && pet::Event::parse(launchData, launchEvent, launchError);
    try {
        // Take the single-instance lock before any window or tray icon appears.
        std::unique_ptr<pet::Receiver> receiver;
        if (!parser.isSet("smoke-test")) {
            receiver = std::make_unique<pet::Receiver>();
            QString receiverError;
            if (!receiver->start(receiverError)) {
                if (!autostarted) { std::fprintf(stderr, "%s\n", qPrintable(receiverError)); return 1; }
                if (hasLaunchEvent) forwardLaunchEvent(launchData);
                return 0;
            }
        }
        const bool persist = !parser.isSet("smoke-test") && !parser.isSet("no-persist");
        QDir().mkpath(pet::packs::dataFolder());
        QLockFile packRuntime(pet::packs::dataFolder() + "/pack-runtime.lock");
        if (!packRuntime.tryLock()) { std::fprintf(stderr, "Another process is using installed packs.\n"); return 1; }
        QString packError;
        if (persist && !pet::packs::applyPending(packError)) qWarning().noquote() << packError;
        const auto preferences = persist ? pet::PreferencesStore().load() : pet::Preferences{};
        // Before any window exists, so everything is created in the chosen language. Headless commands
        // above never translate: the CLI stays English and `hook` stays silent.
        pet::i18n::install(pet::i18n::fromName(preferences.language));
        // The pet for this run: --pet, else the saved choice. One that cannot load is skipped for this run only;
        // the window's player then shows VPet.
        const auto chosen = parser.isSet("pet") ? parser.value("pet") : preferences.pet;
        QString petError;
        // Enabled plugin packs merge into the pet as it activates; --no-persist and the smoke test run without them.
        if (persist) pet::PetLibrary::shared().setPlugins({}, preferences.plugins);
        if (!pet::PetLibrary::shared().activate(chosen, &petError) && chosen != "vpet")
            qWarning().noquote() << QString("Pet \"%1\" is unavailable: %2; using vpet").arg(chosen, petError);
        // Remove only the retired download cache; installed packs are separate.
        if (persist) pet::PetLibrary::shared().removeLegacyDownloads();
        // Read only bounded display metadata here, never scan or hash inactive packs' artwork.
        // Activation validates the selected pack independently of this display-only snapshot.
        pet::PetLibrary::shared().refreshDisplaySnapshot();
        pet::PetWindow window(nullptr, {}, persist);
        if (persist && !parser.isSet("pet")) window.migrateLegacyPet();
        // Only an explicit --state: the window already plays the pet's own `start` cue, whose state a pet names itself.
        if (parser.isSet("state") && !window.player().select(parser.value("state"), true)) {
            std::fprintf(stderr, "%s\n", qPrintable(window.player().error()));
            return 1;
        }
        pet::quota::Service quotas;
        pet::Monitor monitor(window, pet::platform::createFocusService());
        if (persist && !parser.isSet("smoke-test")) monitor.sessionList().setQuotaService(&quotas);
        monitor.locked = pet::platform::createScreenLockQuery(&app); // The application outlives the monitor.
        if (receiver) monitor.listen(std::move(receiver));
        // Direct agent conversations are opt-in: no socket exists, and no message text is shared, until chosen
        // (the preference or --interactions); Settings turns them on and off while the pet runs.
        // Declared in this order so the panel goes before the service it reads.
        std::unique_ptr<pet::interactions::Service> interactionService;
        std::unique_ptr<pet::interactions::Host> interactionHost;
        std::unique_ptr<pet::interactions::BridgeLauncher> bridges;
        std::unique_ptr<pet::ConversationHub> conversations;
        monitor.conversationQuestion = [&](const QString &session) {
            if (!interactionService) return false;
            for (const auto &key : interactionService->keys()) {
                if (key.provider + QChar(0x1f) + key.sessionId != session) continue;
                const auto *conversation = interactionService->find(key);
                if (conversation && conversation->link == pet::interactions::Conversation::Link::Connected && conversation->needsAttention()) return true;
            }
            return false;
        };
        const auto stopConversations = [&] {
            conversations.reset(); bridges.reset(); interactionHost.reset(); interactionService.reset();
        };
        const auto startConversations = [&] {
            if (interactionService) return;
            interactionService = std::make_unique<pet::interactions::Service>();
            interactionHost = std::make_unique<pet::interactions::Host>(*interactionService, pet::platform::createInteractionTransport());
            QString streamError;
            if (!interactionHost->start(streamError)) {
                qWarning().noquote() << "Agent conversations are unavailable:" << streamError;
                stopConversations();
                return;
            }
            conversations = std::make_unique<pet::ConversationHub>(window, *interactionService);
            conversations->setHideExcerpts(window.hideMessagePreviews());
            QObject::connect(&monitor, &pet::Monitor::bubblesChanged, conversations.get(), &pet::ConversationHub::layout);
            conversations->avoid = [&monitor] {
                QVector<QRect> taken;
                for (const QWidget *widget : {static_cast<const QWidget *>(&monitor.bubble()), static_cast<const QWidget *>(&monitor.note()),
                                              static_cast<const QWidget *>(&monitor.sessionList())})
                    if (widget->isVisible()) taken.append(widget->geometry());
                return taken;
            };
            conversations->focusHost = [&monitor, &interactionService](const pet::interactions::ConversationKey &key) {
                const auto *conversation = interactionService ? interactionService->find(key) : nullptr;
                const auto parent = conversation && !conversation->parent.isEmpty()
                    ? key.provider + QChar(0x1f) + conversation->parent : QString();
                return monitor.focusSession(key.provider + QChar(0x1f) + key.sessionId, parent);
            };
            // The packaged OpenCode and Codex bridges; Claude Code reaches the pet through its own hooks.
            bridges = std::make_unique<pet::interactions::BridgeLauncher>();
            bridges->endpoint = pet::platform::interactionEndpoint(); // The bridges' own default is unverified on macOS.
            if (!bridges->start()) qInfo().noquote() << bridges->status();
        };
        if (!parser.isSet("smoke-test")) {
            if (preferences.agentConversations || parser.isSet("interactions")) startConversations();
            QObject::connect(&window, &pet::PetWindow::agentConversationsChanged, &window, [&](bool enabled) {
                if (enabled) startConversations(); else stopConversations();
            });
            QObject::connect(&window, &pet::PetWindow::hideMessagePreviewsChanged, &window, [&](bool hide) {
                if (conversations) conversations->setHideExcerpts(hide);
            });
        }
        // Todo lists live in their own folder; a run that must not touch the user's files has none.
        std::unique_ptr<pet::TodoHub> todos;
        if (persist) {
            todos = std::make_unique<pet::TodoHub>(window, pet::todo::Store::defaultFolder());
            monitor.projectSeen = [&todos](const pet::Event &event) { todos->sessionSeen(event); };
            monitor.todoCommand = [&todos](const QString &command) { todos->command(command); };
            todos->celebrate = [&monitor](const QString &remark) { monitor.todoDone(remark); };
            todos->cleared = [&monitor](const QString &remark) { monitor.todoCleared(remark); };
            todos->stumble = [&monitor] { monitor.todoUndone(); };
            todos->overload = [&monitor] { monitor.todoHeavy(); };
            monitor.todos = {[&todos] { return todos->due(); },
                             [&todos](const QString &key) { todos->finish(key); },
                             [&todos](const QString &key) { todos->showTask(key); },
                             [&todos](const QString &key, int minutes) { todos->snooze(key, minutes); },
                             [&todos](const QString &key) { todos->letGo(key); },
                             [&todos] { return todos->morningLine(); },
                             [&todos] { todos->morningSaid(); },
                             [&todos] { return todos->doneToday(); },
                             [&todos](QDate from, QDate to) { return todos->doneBetween(from, to); }};
            QObject::connect(&window, &pet::PetWindow::quitRequested, todos.get(), &pet::TodoHub::stop);
        }
        std::unique_ptr<pet::updates::Controller> updates;
        std::unique_ptr<pet::packs::Updater> packUpdates;
        if (!parser.isSet("smoke-test") && !parser.isSet("no-persist")) {
            updates = std::make_unique<pet::updates::Controller>();
            monitor.restoreSessions(pet::updates::dataDirectory() + "/sessions.json");
            updates->prepareRestart = [&monitor] { return monitor.checkpointSessions(); };
            window.setUpdates(updates.get());
            QObject::connect(updates.get(), &pet::updates::Controller::restartRequested, &window, &pet::PetWindow::requestQuit);
            updates->start();
            packUpdates = std::make_unique<pet::packs::Updater>(pet::packs::dataFolder());
            packUpdates->checksEnabled = [&updates] { return updates->automaticChecksEnabled(); };
            QObject::connect(updates.get(), &pet::updates::Controller::changed, packUpdates.get(), &pet::packs::Updater::policyChanged);
            packUpdates->start();
        }
        // A chosen pet, an installed pack or a plugin change is read only at startup: when the user asks for it,
        // relaunch by ourselves. Sessions are saved first and restored by the new run.
        const auto clearRestart = qScopeGuard([] { pet::restart::setHandler({}); });
        if (updates) {
            pet::restart::setHandler([&] {
                if (window.quitting()) return;
                monitor.checkpointSessions(); window.requestRestart();
                relaunchArguments = window.relaunchArguments();
            });
            // A background pack update is staged for the next start, like one installed by hand.
            QObject::connect(packUpdates.get(), &pet::packs::Updater::staged, &window, [] { pet::restart::need(pet::restart::Packs); });
        }
        window.show();
        const QString health = parser.value("update-health");
        if (QRegularExpression("^[0-9a-f-]{36}$").match(health).hasMatch()) {
            QTimer::singleShot(2000, &window, [&window, health] {
                if (window.quitting() || !window.player().error().isEmpty()) return;
                QSaveFile file(pet::updates::dataDirectory() + "/health-" + health);
                if (file.open(QIODevice::WriteOnly)) { file.write("ready"); file.commit(); }
            });
        }
        if (hasLaunchEvent) monitor.apply(launchEvent, QDateTime::currentMSecsSinceEpoch());
        if (parser.isSet("preview")) window.showPreview();
        if (parser.isSet("settings")) window.showSettings();
        else if (bool ok = false; parser.isSet("settings-tab")) {
            const int tab = parser.value("settings-tab").toInt(&ok);
            if (ok && tab >= 0) window.showSettingsTab(tab);
        }
        // Says what a restart the user asked for applied, once the pet has arrived.
        if (bool ok = false; parser.isSet("restarted")) {
            const auto note = window.restartedNote(parser.value("restarted").toInt(&ok));
            if (ok && !note.isEmpty()) QTimer::singleShot(1500, &window, [&monitor, note] { monitor.remark(note); });
        }
        if (parser.isSet("smoke-test")) {
            std::printf("Platform: %s; Qt: %s\n", qPrintable(app.platformName()), qVersion());
            std::fflush(stdout);
            QTimer::singleShot(500, &window, [&] { window.player().play("thinking"); window.setPetSize(320); });
            QTimer::singleShot(1000, &window, [&] { window.setOnTop(false); window.setClickThrough(true); });
            // Coarse timers may fire up to 5% early or late: the 15-second recovery
            // armed at 1 s can land as late as ~17 s, so check precisely after that.
            QTimer::singleShot(18000, Qt::PreciseTimer, &window, [&] {
                const bool recovered = !window.clickThrough();
                window.player().play("idle");
                window.setOnTop(true);
                window.recover();
                std::printf("Idle/thinking decoded; automatic input recovery: %s\n", recovered ? "passed" : "FAILED");
                if (!recovered || !window.player().error().isEmpty()) app.exit(1);
                else window.requestQuit();
            });
        }
        exitCode = app.exec();
        relaunch = window.restarting();
    } catch (const std::exception &error) {
        qCritical() << error.what();
        return 1;
    }
    // After the block above, so the single-instance receiver and the pack lock are released: the new run can take them.
    if (relaunch && !pet::launchDetached(QCoreApplication::applicationFilePath(), relaunchArguments))
        qWarning() << "Could not restart Agent Pet; start it again by hand.";
    return exitCode;
}
