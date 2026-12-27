#include "desktop/monitor.h"
#include "desktop/pet_window.h"
#include "desktop/todo_note.h"
#include "desktop/todos.h"
#include <QApplication>
#include <QCheckBox>
#include <QJsonDocument>
#include <QClipboard>
#include <QDragEnterEvent>
#include <QLabel>
#include <QMenu>
#include <QMimeData>
#include <QScrollArea>
#include <QStyleOptionFrame>
#include <QTextBrowser>
#include <QToolButton>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QLabel>
#include <QLineEdit>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QTemporaryDir>
#include <QTest>
#include <QToolButton>
#include <QListWidget>
#include <QTimer>
#include "behavior/runtime.h"
#include "animation/stage.h"
#include "animation/player.h"

using namespace pet;

namespace {
QByteArray readFile(const QString &path) {
    QFile file(path);
    return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
}
void writeFile(const QString &path, const QByteArray &data) {
    QDir().mkpath(QFileInfo(path).absolutePath());
    QFile file(path);
    QVERIFY(file.open(QIODevice::WriteOnly));
    file.write(data);
}
// A pet with its todo lists in a temporary folder.
struct Desk {
    QTemporaryDir temp;
    PetWindow window{nullptr, {}, false};
    QStringList remarks;
    qint64 now = 100000;
    QDateTime wall{QDate(2026, 12, 13), QTime(14, 0)};
    TodoHub hub;
    Desk() : hub(window, temp.path() + "/todo") {
        hub.clock = [this] { return now; };
        hub.now = [this] { return wall; };
        hub.celebrate = [this](const QString &remark) { remarks << remark; };
        window.show();
    }
    QString root() const { return QFileInfo(temp.path()).canonicalFilePath(); }
    QString inbox() const { return temp.path() + "/todo/inbox.md"; }
    TodoPanel &panel() { return hub.panel(); }
    // The panel opens on the overview; this goes on to a list's own page.
    void openList(const QString &slug = todo::Store::inbox) {
        hub.open();
        panel().showList(slug);
    }
    // The titles of the rows under a heading or project.
    QStringList under(const QString &title) {
        QStringList shown;
        if (auto *head = row(title))
            for (int i = 0; i < head->childCount(); ++i) shown << head->child(i)->text(0);
        return shown;
    }
    QStringList top() {
        QStringList shown;
        for (int i = 0; i < tree()->topLevelItemCount(); ++i) shown << tree()->topLevelItem(i)->text(0);
        return shown;
    }
    // Closes the panel and opens it again, `seconds` later.
    void reopen(int seconds) {
        panel().close();
        now += seconds * 1000LL;
        hub.open();
    }
    QWidget *switcher() { return panel().findChild<QWidget *>("todoSwitcher"); }
    QLineEdit *search() { return panel().findChild<QLineEdit *>("todoSearch"); }
    // The lists the switcher offers, by name.
    QStringList offered() {
        QStringList shown;
        auto *rows = panel().findChild<QListWidget *>("todoSwitchRows");
        for (int i = 0; i < rows->count(); ++i) shown << rows->item(i)->text();
        return shown;
    }
    void openSwitcher() { part<QToolButton>("todoLists")->click(); }
    template<typename T> T *part(const char *name) { return panel().findChild<T *>(name); }
    TodoTree *tree() { return panel().findChild<TodoTree *>(); }
    QTreeWidgetItem *row(const QString &title) {
        const auto items = tree()->findItems(title, Qt::MatchExactly | Qt::MatchRecursive);
        return items.value(0);
    }
    void add(const QString &title) {
        auto *field = part<QPlainTextEdit>("todoAdd");
        field->setPlainText(title);
        QTest::keyClick(field, Qt::Key_Return, Qt::ControlModifier);
    }
    void press(const QString &title, Qt::Key key) {
        auto *item = row(title);
        QVERIFY(item);
        tree()->setCurrentItem(item);
        QTest::keyClick(tree(), key);
        QCoreApplication::processEvents(); // The panel acts once the tree's event is over.
    }
    // Opens a row's menu and takes the action of that name, or whatever `act` does with the menu.
    void choose(const QString &title, const std::function<void(QMenu &)> &act) {
        auto *item = row(title);
        QVERIFY2(item, qPrintable(title));
        tree()->setCurrentItem(item);
        bool acted = false;
        QTimer timer;
        QObject::connect(&timer, &QTimer::timeout, [&] {
            auto *menu = qobject_cast<QMenu *>(QApplication::activePopupWidget());
            if (!menu || acted) return;
            acted = true;
            act(*menu);
            menu->close();
        });
        timer.start(5);
        QTest::keyClick(tree(), Qt::Key_F10, Qt::ShiftModifier);
        QTRY_VERIFY(acted);
        QCoreApplication::processEvents();
    }
    void choose(const QString &title, const QString &action) {
        choose(title, [&](QMenu &menu) {
            auto *found = menu.findChild<QAction *>(action);
            QVERIFY2(found && found->isEnabled(), qPrintable(action));
            found->trigger();
        });
    }
    QPushButton *filter(const char *which) {
        for (auto *button : panel().findChildren<QPushButton *>("tab"))
            if (button->property("filter").toString() == which) return button;
        return nullptr;
    }
    void session(const QString &project, const QString &kind = "prompt") {
        Event event;
        event.provider = "claude"; event.session = "s"; event.kind = kind; event.project = project;
        hub.sessionSeen(event);
    }
};

// The desk with the monitor that rings for it, wired as main.cpp does.
struct Office : Desk {
    Monitor monitor{window};
    QPoint pointer{1, 1};
    qint64 time = QDateTime::currentMSecsSinceEpoch();
    Office() {
        window.setEasterEggsEnabled(false);
        window.setEyeMinutes(0); window.setWaterMinutes(0); window.setMovementMinutes(0);
        monitor.pointer = [this] { return pointer; };
        hub.celebrate = [this](const QString &remark) { remarks << remark; };
        monitor.todos = {[this] { return hub.due(); },
                         [this](const QString &key) { hub.finish(key); },
                         [this](const QString &key) { hub.showTask(key); },
                         [this](const QString &key, int minutes) { hub.snooze(key, minutes); },
                         [this](const QString &key) { hub.letGo(key); },
                         [this] { return hub.morningLine(); },
                         [this] { hub.morningSaid(); },
                         [this] { return hub.doneToday(); }};
    }
    // The user moves the pointer and `seconds` of wall clock pass, a few at a time so that the pet keeps watching.
    void pass(int seconds) {
        do {
            const int step = qMin(seconds, 30);
            seconds -= step; wall = wall.addSecs(step); time += step * 1000;
            pointer += QPoint(1, 0);
            monitor.update(time);
        } while (seconds > 0);
    }
    // Reads the files, then lets the morning line pass, which stays up for some real seconds.
    void start() {
        hub.reload();
        pass(1);
        monitor.note().hide();
    }
    bool press(const char *button) {
        auto *found = monitor.note().findChild<QPushButton *>(button);
        if (!found || found->isHidden()) return false;
        found->click();
        return true;
    }
    bool done() {
        for (auto *button : monitor.note().findChildren<QPushButton *>())
            if (!button->isHidden() && button->text() == "Done") { button->click(); return true; }
        return false;
    }
};
}

class TodoUiTests : public QObject {
    Q_OBJECT
private slots:
    void theChipCountsAndTogglesThePanel() {
        Desk desk;
        QCOMPARE(desk.window.todoCount(), 0);
        QVERIFY(!desk.window.todoChip().isEmpty()); // The mark alone with nothing open.
        QTest::mouseClick(&desk.window, Qt::LeftButton, {}, desk.window.todoChip().center());
        QVERIFY(desk.panel().isVisible());
        QVERIFY(!desk.window.dragged());
        desk.add("One");
        desk.add("Two");
        QCOMPARE(desk.window.todoCount(), 2);
        desk.now += 1000;
        QTest::mouseClick(&desk.window, Qt::LeftButton, {}, desk.window.todoChip().center());
        QVERIFY(!desk.panel().isVisible());
        QCOMPARE(desk.window.todoCount(), 2);
        desk.window.setTodoCounterShown(false);
        QVERIFY(desk.window.todoChip().isEmpty());
    }
    void aClickThatClosedThePanelDoesNotReopenIt() {
        Desk desk;
        desk.hub.open();
        desk.panel().close(); // As the outside click on the chip does, just before the click arrives.
        desk.hub.toggle();
        QVERIFY(!desk.panel().isVisible());
        desk.now += 1000;
        desk.hub.toggle();
        QVERIFY(desk.panel().isVisible());
    }
    void escapeClosesThePanelNotThePet() {
        Desk desk;
        desk.hub.open();
        QTest::keyClick(desk.part<QPlainTextEdit>("todoAdd"), Qt::Key_Escape);
        QVERIFY(!desk.panel().isVisible());
        QVERIFY(!desk.window.quitting());
    }
    void aNewProjectIsAskedAboutOnce() {
        Desk desk;
        const auto api = desk.root() + "/api";
        QDir().mkpath(api);
        desk.session(api, "session_start");
        desk.hub.open();
        QVERIFY(desk.panel().asking());
        desk.part<QToolButton>("todoNotNow")->click();
        QVERIFY(!desk.panel().asking());
        desk.reopen(1);
        QVERIFY(!desk.panel().asking()); // Not until its next session.
        desk.panel().close();
        desk.session(api, "session_start");
        desk.now += 1000;
        desk.hub.open();
        QVERIFY(desk.panel().asking());
        auto *create = desk.part<QPushButton>("todoCreate");
        QVERIFY(create->accessibleName().contains("api"));
        create->click();
        QCOMPARE(desk.panel().list(), QString("api"));
        QCOMPARE(desk.hub.store().match(api), QString("api"));
        desk.add("From the project");
        QCOMPARE(desk.window.todoCount(), 1);
    }
    void theStripFollowsTheLatestPrompt() {
        Desk desk;
        const auto a = desk.root() + "/a", b = desk.root() + "/b";
        QDir().mkpath(a); QDir().mkpath(b);
        auto &store = desk.hub.store();
        store.create("a", todo::inspect(a));
        store.create("b", todo::inspect(b));
        desk.session(a);
        desk.hub.open();
        auto *strip = desk.part<QPushButton>("todoSession");
        QVERIFY(strip->isVisible());
        QVERIFY(strip->text().contains("a"));
        desk.session(b);
        QVERIFY(strip->text().contains("b"));
        desk.session(a, "tool_start"); // Another session working does not steal it.
        QVERIFY(strip->text().contains("b"));
        QCOMPARE(desk.top().value(0), QString("b")); // First, even with nothing in it.
        QCOMPARE(desk.part<QLabel>("todoBanner")->text(), QString("All done"));
        strip->click();
        QCOMPARE(desk.panel().list(), QString("b"));
    }
    void theChipCountsEveryList() {
        Desk desk;
        const auto a = desk.root() + "/a";
        QDir().mkpath(a);
        auto &store = desk.hub.store();
        store.create("a", todo::inspect(a));
        store.edit("a", [](todo::Document &d) { return d.add("one"); });
        store.edit(todo::Store::inbox, [](todo::Document &d) { return d.add("loose"); });
        desk.hub.reload();
        QCOMPARE(desk.window.todoCount(), 2);
        desk.session(a);
        desk.openList("a");
        QCOMPARE(desk.window.todoCount(), 2); // Whatever is on screen.
        desk.panel().close();
        store.remove("a");
        desk.hub.reload();
        QCOMPARE(desk.window.todoCount(), 1);
    }
    void tickingMovesToDoneCelebratesOnceAndUndoes() {
        Desk desk;
        desk.hub.open();
        desk.add("One"); desk.add("Two"); desk.add("Three");
        desk.press("One", Qt::Key_Space);
        QVERIFY(readFile(desk.inbox()).contains("## Done\n- [x] One"));
        QCOMPARE(desk.remarks, QStringList({"Done! 2 to go."}));
        QCOMPARE(desk.window.todoCount(), 2);
        desk.now += 5000;
        desk.press("Two", Qt::Key_Space);
        QCOMPARE(desk.remarks.size(), 1); // A batch of ticks celebrates once.
        auto *undo = desk.part<QPushButton>("todoAction");
        QVERIFY(undo->isVisible());
        undo->click();
        QVERIFY(readFile(desk.inbox()).contains("- [ ] Two"));
        QCOMPARE(desk.window.todoCount(), 2);
        QVERIFY(desk.panel().undo()); // Ctrl+Z walks further back.
        QVERIFY(readFile(desk.inbox()).contains("- [ ] One"));
        desk.now += 20000;
        desk.press("One", Qt::Key_Space); desk.press("Two", Qt::Key_Space);
        desk.now += 20000;
        desk.press("Three", Qt::Key_Space);
        QCOMPARE(desk.remarks.last(), QString("All done!"));
    }
    void doneStartsCollapsed() {
        Desk desk;
        writeFile(desk.inbox(), "## Now\n- [ ] open\n\n## Done\n- [x] a\n- [x] b\n");
        desk.openList();
        auto *done = desk.row("Done");
        QVERIFY(done);
        QVERIFY(!done->isExpanded());
        QCOMPARE(done->data(0, TodoTree::CountRole).toInt(), 2);
        done->setExpanded(true);
        desk.panel().reload();
        desk.press("a", Qt::Key_Space);
        QVERIFY(desk.row("Done")->isExpanded()); // It stays as the user left it.
    }
    void tickingKeepsDoneFoldedAndSelectsTheNextTask() {
        Desk desk;
        writeFile(desk.inbox(), "## Now\n- [ ] a\n- [ ] b\n\n## Done\n- [x] z\n");
        desk.openList();
        desk.press("a", Qt::Key_Space);
        QVERIFY(!desk.row("Done")->isExpanded());
        QCOMPARE(desk.tree()->currentItem(), desk.row("b"));
        QTest::keyClick(desk.tree(), Qt::Key_Space);
        QCoreApplication::processEvents();
        QCOMPARE(desk.hub.store().load(todo::Store::inbox).openCount(), 0);
    }
    void keysDeleteAndRename() {
        Desk desk;
        desk.hub.open();
        desk.add("Old"); desk.add("Gone");
        desk.press("Gone", Qt::Key_Delete);
        QVERIFY(!readFile(desk.inbox()).contains("Gone"));
        QVERIFY(desk.part<QLabel>("todoStatus")->text().contains("deleted"));
        desk.press("Old", Qt::Key_F2);
        auto *editor = desk.tree()->findChild<QLineEdit *>();
        QVERIFY(editor);
        editor->setText("New");
        QTest::keyClick(editor, Qt::Key_Return);
        QCoreApplication::processEvents();
        QVERIFY(readFile(desk.inbox()).contains("- [ ] New"));
        QTRY_VERIFY(desk.row("New"));
        desk.press("New", Qt::Key_N); // Typing goes to the add box.
        QCOMPARE(desk.part<QPlainTextEdit>("todoAdd")->toPlainText(), QString("n"));
    }
    void anOutsideChangeIsReadAgain() {
        Desk desk;
        desk.hub.open();
        desk.add("Mine");
        writeFile(desk.inbox(), "- [ ] Theirs\n- [ ] And another\n");
        QTRY_VERIFY(desk.row("Theirs")); // Through the file watcher.
        QCOMPARE(desk.window.todoCount(), 2);
    }
    void markdownSavesWhatWasTyped() {
        Desk desk;
        writeFile(desk.inbox(), "## Now\r\n- [ ] a\r\n");
        desk.openList();
        auto *tab = desk.panel().findChildren<QPushButton *>("tab").value(1);
        tab->click();
        auto *editor = desk.part<QPlainTextEdit>("todoMarkdown");
        QCOMPARE(editor->toPlainText(), QString("## Now\n- [ ] a\n"));
        editor->appendPlainText("- [ ] b");
        QTRY_COMPARE(readFile(desk.inbox()), QByteArray("## Now\r\n- [ ] a\r\n\r\n- [ ] b"));
        QCOMPARE(desk.window.todoCount(), 2);
    }
    void typedTextNeverOverwritesAnOutsideChange() {
        Desk desk;
        writeFile(desk.inbox(), "- [ ] a\n");
        desk.openList();
        desk.panel().findChildren<QPushButton *>("tab").value(1)->click();
        auto *editor = desk.part<QPlainTextEdit>("todoMarkdown");
        editor->setPlainText("- [ ] mine\n");
        writeFile(desk.inbox(), "- [ ] theirs\n");
        QVERIFY(!desk.panel().flush());
        QCOMPARE(readFile(desk.inbox()), QByteArray("- [ ] theirs\n"));
        QVERIFY(!desk.panel().showOverview()); // The text stays until it is decided.
        auto *keep = desk.part<QPushButton>("todoOtherAction");
        QVERIFY(keep->isVisible());
        keep->click();
        QCOMPARE(readFile(desk.inbox()), QByteArray("- [ ] mine\n"));
        editor->setPlainText("- [ ] more\n");
        writeFile(desk.inbox(), "- [ ] theirs again\n");
        QVERIFY(!desk.panel().flush());
        desk.part<QPushButton>("todoAction")->click(); // Reload.
        QCOMPARE(editor->toPlainText(), QString("- [ ] theirs again\n"));
    }
    void theOverviewShowsEveryOpenTask() {
        Desk desk;
        auto &store = desk.hub.store();
        const auto shop = store.create("web-shop"), api = store.create("api-gateway");
        for (const auto *title : {"one", "two", "three"}) store.edit(shop, [&](todo::Document &d) { return d.add(title); });
        for (const auto *title : {"four", "five"}) store.edit(api, [&](todo::Document &d) { return d.add(title); });
        store.create("blog");
        desk.hub.open();
        QVERIFY(desk.panel().list().isEmpty());
        QCOMPARE(desk.top(), QStringList({"api-gateway", "web-shop", "Empty lists (2)"}));
        QCOMPARE(desk.under("web-shop"), QStringList({"one", "two", "three"})); // One group: no label.
        QCOMPARE(desk.under("api-gateway"), QStringList({"four", "five"}));
        QCOMPARE(desk.under("Empty lists (2)"), QStringList({"blog", "Inbox"}));
        QVERIFY(!desk.row("Empty lists (2)")->isExpanded());
        QVERIFY(desk.part<QToolButton>("todoTarget")->isVisible());
    }
    void theOverviewOrdersAndLabelsProjects() {
        Desk desk;
        auto &store = desk.hub.store();
        const auto a = desk.root() + "/zebra";
        QDir().mkpath(a);
        store.create("zebra", todo::inspect(a));
        store.create("alpha");
        writeFile(store.path("zebra"), "## Now\n- [ ] plain\n- [ ] late @2026-12-01\n\n## Next\n- [ ] then\n\n## Done\n- [x] old\n");
        writeFile(store.path("alpha"), "- [ ] x\n");
        writeFile(desk.inbox(), "- [ ] loose\n");
        desk.session(a);
        desk.hub.open();
        QCOMPARE(desk.top(), QStringList({"zebra", "alpha", "Inbox"}));
        QCOMPARE(desk.under("zebra"), QStringList({"Now", "late", "plain", "Next", "then"}));
        QVERIFY(!desk.row("old"));
        QCOMPARE(desk.row("zebra")->data(0, TodoTree::CountRole).toInt(), 3);
        QCOMPARE(desk.row("zebra")->data(0, TodoTree::UrgencyRole).toInt(), int(TodoTree::Overdue));
    }
    void theOverviewTicksRenamesDeletesAndUndoes() {
        Desk desk;
        auto &store = desk.hub.store();
        const auto slug = store.create("alpha");
        for (const auto *title : {"a", "b", "c"}) store.edit(slug, [&](todo::Document &d) { return d.add(title); });
        desk.hub.open();
        desk.press("a", Qt::Key_Space);
        QVERIFY(readFile(store.path(slug)).contains("- [x] a"));
        QVERIFY(!desk.row("a"));
        desk.press("b", Qt::Key_F2);
        auto *editor = desk.tree()->findChild<QLineEdit *>();
        QVERIFY(editor);
        editor->setText("bee");
        QTest::keyClick(editor, Qt::Key_Return);
        QCoreApplication::processEvents();
        QTRY_VERIFY(desk.row("bee"));
        desk.press("c", Qt::Key_Delete);
        QVERIFY(!readFile(store.path(slug)).contains("- [ ] c"));
        desk.panel().showList(slug); // Undo outlives the change of page.
        QVERIFY(desk.panel().undo());
        QVERIFY(desk.panel().undo());
        QVERIFY(desk.panel().undo());
        QCOMPARE(store.load(slug).openCount(), 3);
        QVERIFY(!readFile(store.path(slug)).contains("bee"));
    }
    // The click opens the editor inside the view's mouse release, which then clears its state: Return used to
    // open the editor again with the old title.
    void aClickOnTheWordsEditsATask() {
        Desk desk;
        auto &store = desk.hub.store();
        const auto slug = store.create("alpha");
        store.edit(slug, [](todo::Document &d) { return d.add("first task here"); });
        desk.hub.open();
        const auto rect = desk.tree()->visualItemRect(desk.row("first task here"));
        QTest::mouseClick(desk.tree()->viewport(), Qt::LeftButton, {}, QPoint(rect.left() + 60, rect.top() + 12));
        QVERIFY(desk.tree()->editing());
        auto *editor = desk.tree()->findChild<QLineEdit *>();
        editor->setText("bee");
        QTest::keyClick(editor, Qt::Key_Return);
        QTRY_VERIFY(readFile(store.path(slug)).contains("- [ ] bee\n"));
    }
    void subtasksHangUnderTheirTask() {
        Desk desk;
        writeFile(desk.inbox(), "- [ ] ship\n  Notes.\n  - [ ] write tests\n  - [x] build \u2713""2026-12-13\n- [ ] plain\n"
                                "## Done\n- [x] old\n  - [x] part \u2713""2026-12-12\n");
        desk.openList();
        auto *ship = desk.row("ship");
        QVERIFY(ship);
        QCOMPARE(ship->childCount(), 2);
        QCOMPARE(ship->child(0)->text(0), QString("write tests"));
        QCOMPARE(ship->child(0)->data(0, TodoTree::KindRole).toInt(), int(TodoTree::Subtask));
        QVERIFY(!ship->child(0)->data(0, TodoTree::SubDoneRole).toBool());
        QVERIFY(ship->child(1)->data(0, TodoTree::SubDoneRole).toBool());
        QCOMPARE(ship->data(0, TodoTree::ProgressRole).toString(), QString("1/2"));
        QVERIFY(ship->data(0, Qt::AccessibleTextRole).toString().contains("1 of 2 subtasks done"));
        QCOMPARE(ship->data(0, TodoTree::PreviewRole).toString(), QString("Notes.")); // The preview skips subtasks.
        QVERIFY(ship->isExpanded());
        QCOMPARE(desk.row("plain")->childCount(), 0);
        QVERIFY(desk.row("plain")->data(0, TodoTree::ProgressRole).toString().isEmpty());
        // A finished task shows how far it got, not its subtasks.
        QCOMPARE(desk.row("old")->childCount(), 0);
        QCOMPARE(desk.row("old")->data(0, TodoTree::ProgressRole).toString(), QString("1/1"));
        // Space ticks the subtask where it stands; the task stays open and the selection stays on the subtask.
        desk.tree()->setCurrentItem(ship->child(0));
        QTest::keyClick(desk.tree(), Qt::Key_Space);
        QTRY_VERIFY(readFile(desk.inbox()).contains("  - [x] write tests \u2713""2026-12-13\n"));
        QTRY_COMPARE(desk.row("ship")->data(0, TodoTree::ProgressRole).toString(), QString("2/2"));
        QVERIFY(desk.row("ship")->data(0, TodoTree::SubDoneRole).toBool());
        QVERIFY(desk.tree()->currentItem());
        QCOMPARE(desk.tree()->currentItem()->text(0), QString("write tests"));
        QVERIFY(desk.remarks.isEmpty()); // A subtask is not a celebration.
        QCOMPARE(desk.hub.panel().findChild<QLabel *>("todoStatus")->text(), QString());
        QVERIFY(desk.panel().undo()); // Ctrl+Z takes it back.
        QVERIFY(readFile(desk.inbox()).contains("  - [ ] write tests\n"));
        // Delete takes the subtask, not the task.
        desk.press("build", Qt::Key_Delete);
        QTRY_VERIFY(!readFile(desk.inbox()).contains("build"));
        QVERIFY(readFile(desk.inbox()).contains("- [ ] ship\n  Notes.\n  - [ ] write tests\n"));
        QVERIFY(desk.row("ship"));
        // The overview lists them too.
        desk.panel().showOverview(true);
        QVERIFY(desk.row("write tests"));
        QCOMPARE(desk.row("write tests")->parent(), desk.row("ship"));
    }
    void aClickOutsideStillClosesThePanel() {
        // Closing one of its own menus can leave no window active for a moment; that alone keeps it open,
        // but another window taking over is a click outside.
        Desk desk;
        desk.openList();
        QTRY_VERIFY(desk.panel().isVisible());
        desk.panel().activateWindow();
        QTRY_VERIFY(desk.panel().isActiveWindow());
        QWidget other;
        other.show();
        other.activateWindow();
        QTRY_VERIFY(other.isActiveWindow());
        QTRY_VERIFY(!desk.panel().isVisible());
    }
    void aSubtaskIsAddedFromTheRowMenuAndEditedOnTheWords() {
        Desk desk;
        writeFile(desk.inbox(), "- [ ] ship\n- [ ] other\n");
        desk.openList();
        desk.choose("ship", "todoAddSubtask");
        QTRY_VERIFY(desk.tree()->editing());
        auto *editor = desk.tree()->findChild<QLineEdit *>();
        QVERIFY(editor);
        // The box leaves its words whole: a subtask's row is short, and the panel pads its text fields.
        QStyleOptionFrame frame;
        frame.initFrom(editor);
        frame.lineWidth = 1;
        QTRY_VERIFY(editor->isVisible());
        const int room = editor->style()->subElementRect(QStyle::SE_LineEditContents, &frame, editor).height();
        QVERIFY2(room >= editor->fontMetrics().height(), qPrintable(QString("%1 < %2").arg(room).arg(editor->fontMetrics().height())));
        editor->setText("write tests");
        QTest::keyClick(editor, Qt::Key_Return);
        QTRY_VERIFY(readFile(desk.inbox()).contains("- [ ] ship\n  - [ ] write tests\n- [ ] other\n"));
        // The box opens again for the next one, and Escape ends it without leaving an empty row.
        QTRY_VERIFY(desk.tree()->editing());
        editor = desk.tree()->findChild<QLineEdit *>();
        editor->setText("review");
        QTest::keyClick(editor, Qt::Key_Return);
        QTRY_VERIFY(readFile(desk.inbox()).contains("  - [ ] write tests\n  - [ ] review\n- [ ] other\n"));
        QTRY_VERIFY(desk.tree()->editing());
        QTest::keyClick(desk.tree()->findChild<QLineEdit *>(), Qt::Key_Escape);
        QTRY_VERIFY(!desk.tree()->editing());
        QTRY_COMPARE(desk.row("ship")->childCount(), 2);
        QCOMPARE(desk.row("ship")->data(0, TodoTree::ProgressRole).toString(), QString("0/2"));
        // A click on a subtask's words edits it; its box ticks it.
        auto *sub = desk.row("review");
        const auto rect = desk.tree()->visualItemRect(sub);
        QTest::mouseClick(desk.tree()->viewport(), Qt::LeftButton, {}, QPoint(rect.left() + 70, rect.center().y()));
        QVERIFY(desk.tree()->editing());
        editor = desk.tree()->findChild<QLineEdit *>();
        QCOMPARE(editor->text(), QString("review"));
        editor->setText("review it");
        QTest::keyClick(editor, Qt::Key_Return);
        QTRY_VERIFY(readFile(desk.inbox()).contains("  - [ ] review it\n"));
        QTRY_VERIFY(desk.row("review it"));
        const auto box = desk.tree()->visualItemRect(desk.row("review it"));
        QTest::mouseClick(desk.tree()->viewport(), Qt::LeftButton, {}, QPoint(box.left() + 20, box.center().y()));
        QTRY_VERIFY(readFile(desk.inbox()).contains("  - [x] review it"));
        // The menu of a subtask deletes it.
        desk.choose("review it", "todoDeleteSubtask");
        QTRY_VERIFY(!readFile(desk.inbox()).contains("review it"));
        QVERIFY(readFile(desk.inbox()).contains("  - [ ] write tests\n"));
    }
    void subtasksTypedInTheAddBoxAndTheMarkdownViewAreSubtasks() {
        Desk desk;
        desk.openList();
        auto *field = desk.part<QPlainTextEdit>("todoAdd");
        field->setPlainText("Plan the launch\n- [ ] book the room\n- [ ] send invites");
        QTest::keyClick(field, Qt::Key_Return, Qt::ControlModifier);
        QCOMPARE(desk.row("Plan the launch")->childCount(), 2);
        QCOMPARE(desk.row("Plan the launch")->data(0, TodoTree::ProgressRole).toString(), QString("0/2"));
        QVERIFY(desk.row("Plan the launch")->data(0, TodoTree::PreviewRole).toString().isEmpty()); // No note of its own.
    }
    void aTaskMovedToAnotherListKeepsItsSubtasks() {
        Desk desk;
        auto &store = desk.hub.store();
        const auto other = store.create("elsewhere");
        writeFile(desk.inbox(), "- [ ] ship\n  - [ ] one\n  - [x] two\n");
        desk.openList();
        desk.choose("ship", [&](QMenu &menu) {
            for (auto *action : menu.findChildren<QAction *>("todoList"))
                if (action->data().toString() == other) { action->trigger(); return; }
            QFAIL("no list to move to");
        });
        QTRY_VERIFY(!readFile(desk.inbox()).contains("ship"));
        QVERIFY(readFile(store.path(other)).contains("- [ ] ship\n  - [ ] one\n  - [x] two\n"));
    }
    void theRecapCountsWhatWasFinishedToday() {
        Office office;
        writeFile(office.inbox(), "- [ ] still open\n  - [x] half \u2713""2026-12-13\n## Done\n- [x] ship it \u2713""2026-12-13\n  - [x] part \u2713""2026-12-13\n"
                                  "- [x] write docs \u2713""2026-12-13\n- [x] yesterday \u2713""2026-12-12\n");
        office.start();
        office.monitor.showRecap();
        QCOMPARE(office.monitor.note().text(), QString("Today: 2 tasks done"));
        QVERIFY(office.monitor.note().hasDetails());
        QTest::mouseClick(&office.monitor.note(), Qt::LeftButton);
        const auto details = office.monitor.note().text();
        QVERIFY2(details.contains(QString::fromUtf8("\u2713 ship it")), qPrintable(details));
        QVERIFY(details.contains(QString::fromUtf8("\u2713 write docs")));
        QVERIFY(!details.contains("yesterday"));
        QVERIFY(details.contains("2 subtasks done"));
        // A task cleared out of Done is still today's.
        QVERIFY(office.hub.store().clearDone(todo::Store::inbox));
        QCOMPARE(office.hub.doneToday().titles.size(), 2);
        // The titles are never kept: the recap file has counts only.
        QVERIFY(!office.monitor.recap().toJson().keys().contains("tasks"));
        QVERIFY(!QJsonDocument(office.monitor.recap().toJson()).toJson().contains("ship it"));
    }
    void aMessageOfSeveralLinesReadsAsAHeadlineAndItsDetails() {
        Office office;
        auto &note = office.monitor.note();
        const auto words = [&] { return note.findChild<QLabel *>()->text(); };
        // One line is said as it always was.
        note.say("Just a line <b>", office.window.figure(), office.window.screenAreas());
        QCOMPARE(note.findChild<QLabel *>()->textFormat(), Qt::PlainText);
        QCOMPARE(note.text(), QString("Just a line <b>"));
        // Several: the first is the headline, the rest sits under it in a lighter ink, and nothing is read as markup.
        note.say("Have you clocked in today?\n2 tasks due <today>.", office.window.figure(), office.window.screenAreas());
        QCOMPARE(note.findChild<QLabel *>()->textFormat(), Qt::RichText);
        QVERIFY(words().contains("<b>Have you clocked in today?</b>"));
        QVERIFY(words().contains("2 tasks due &lt;today&gt;."));
        QCOMPARE(note.text(), QString("Have you clocked in today?\n2 tasks due <today>.")); // The plain words, for the tray and the tests.
        // A summary wraps between its parts, not inside one.
        note.say("Today: 3 turns \u00b7 longest run 22 min", office.window.figure(), office.window.screenAreas());
        QCOMPARE(words(), QString::fromUtf8("Today:\u00a03\u00a0turns \u00b7 longest\u00a0run\u00a022\u00a0min"));
        QCOMPARE(note.text(), QString::fromUtf8("Today: 3 turns \u00b7 longest run 22 min"));
        // A very long message is cut where it stops being a bubble.
        QStringList lines;
        for (int i = 0; i < 20; ++i) lines << QString("line %1").arg(i);
        note.say(lines.join('\n'), office.window.figure(), office.window.screenAreas());
        QVERIFY(words().contains("line 7"));
        QVERIFY(!words().contains("line 8"));
        // A card is drawn as given, in a column wide enough for its counts, and the click still brings it up.
        note.say("Today: 2 tasks done", office.window.figure(), office.window.screenAreas(), "Today's recap\n2 tasks done", 7000,
                 Recap::breakdownHtml(RecapDay{}, {{"Ship"}, 0}));
        QCOMPARE(note.text(), QString("Today: 2 tasks done"));
        QTest::mouseClick(&note, Qt::LeftButton);
        QCOMPARE(note.findChild<QLabel *>()->textFormat(), Qt::RichText);
        QVERIFY(words().contains("Ship"));
        QVERIFY(note.findChild<QLabel *>()->minimumWidth() >= 200);
        QCOMPARE(note.text(), QString("Today's recap\n2 tasks done"));
    }
    void aLongProjectIsShownWhole() {
        Desk desk;
        QByteArray file = "## Now\n";
        for (int i = 0; i < 40; ++i) file += "- [ ] task " + QByteArray::number(i) + "\n";
        writeFile(desk.inbox(), file);
        desk.hub.open();
        QCOMPARE(desk.under("Inbox").size(), 40);
    }
    void aHeavyLoadIsRemarkedOn() {
        Desk desk;
        const auto tasks = [&](int count) {
            QByteArray file = "## Now\n";
            for (int i = 0; i < count; ++i) file += "- [ ] task " + QByteArray::number(i) + "\n";
            writeFile(desk.inbox(), file);
            desk.hub.reload();
        };
        desk.hub.open();
        auto *nudge = desk.part<QLabel>("todoNudge");
        tasks(14);
        QVERIFY(!nudge->isVisible());
        tasks(15);
        QVERIFY(nudge->isVisible());
        QVERIFY(nudge->text().contains("15"));
        const auto line = nudge->text();
        desk.reopen(1000);
        QCOMPARE(nudge->text(), line); // The same all day.
        desk.part<QToolButton>("todoNudgeClose")->click();
        QVERIFY(!nudge->isVisible());
        desk.reopen(1000);
        tasks(16);
        QVERIFY(!nudge->isVisible());
        tasks(30); // A level up is worth saying.
        QVERIFY(nudge->isVisible());
        desk.part<QToolButton>("todoNudgeClose")->click();
        desk.wall = desk.wall.addDays(1);
        desk.reopen(1000);
        QVERIFY(nudge->isVisible());
    }
    void reopeningSoonReturnsToThePlace() {
        Desk desk;
        auto &store = desk.hub.store();
        const auto slug = store.create("alpha");
        for (const auto *title : {"a", "b"}) store.edit(slug, [&](todo::Document &d) { return d.add(title); });
        desk.openList(slug);
        desk.tree()->setCurrentItem(desk.row("b"));
        desk.reopen(119);
        QCOMPARE(desk.panel().list(), slug);
        QCOMPARE(desk.tree()->currentItem(), desk.row("b"));
        desk.reopen(121);
        QVERIFY(desk.panel().list().isEmpty());
        desk.panel().showList(slug);
        desk.panel().close();
        store.remove(slug);
        desk.now += 1000;
        desk.hub.open();
        QVERIFY(desk.panel().list().isEmpty());
    }
    void goingBackKeepsTheOverviewSelection() {
        Desk desk;
        auto &store = desk.hub.store();
        const auto slug = store.create("alpha");
        for (const auto *title : {"a", "b"}) store.edit(slug, [&](todo::Document &d) { return d.add(title); });
        desk.hub.open();
        desk.tree()->setCurrentItem(desk.row("b"));
        desk.row("alpha");
        desk.panel().showList(slug);
        QTest::keyClick(desk.tree(), Qt::Key_Backspace);
        QVERIFY(desk.panel().list().isEmpty());
        QCOMPARE(desk.tree()->currentItem(), desk.row("b"));
        desk.panel().showList(slug);
        QTest::keyClick(desk.tree(), Qt::Key_Escape); // A step back, not away.
        QVERIFY(desk.panel().isVisible());
        QVERIFY(desk.panel().list().isEmpty());
        desk.tree()->setCurrentItem(desk.row("alpha"));
        QTest::keyClick(desk.tree(), Qt::Key_Return, Qt::ControlModifier);
        QTRY_COMPARE(desk.panel().list(), slug);
    }
    void theOverviewAddsWhereItSays() {
        Desk desk;
        auto &store = desk.hub.store();
        const auto a = desk.root() + "/a", b = desk.root() + "/b";
        QDir().mkpath(a); QDir().mkpath(b);
        store.create("a", todo::inspect(a));
        store.create("b", todo::inspect(b));
        desk.hub.open();
        auto *target = desk.part<QToolButton>("todoTarget");
        QVERIFY(target->text().contains("Inbox"));
        desk.session(a);
        QVERIFY(target->text().contains("Into: a"));
        desk.add("in a");
        QCOMPARE(store.load("a").openCount(), 1);
        QCOMPARE(desk.tree()->currentItem(), desk.row("in a"));
        QCOMPARE(desk.part<QLabel>("todoStatus")->text(), QString("Added to a"));
        desk.part<QPlainTextEdit>("todoAdd")->setPlainText("half written");
        desk.session(b);
        QVERIFY(target->text().contains("Into: a")); // A draft stays aimed where it was.
        desk.part<QPlainTextEdit>("todoAdd")->clear();
        desk.session(a);
        desk.session(b);
        QVERIFY(target->text().contains("Into: b"));
        target->click(); // Choosing only retargets.
        QVERIFY(desk.switcher()->isVisible());
        QVERIFY(!desk.offered().contains("Overview"));
        QVERIFY(!desk.offered().contains("+ New list…"));
        QTest::keyClicks(desk.search(), "inb");
        QTest::keyClick(desk.search(), Qt::Key_Return);
        QVERIFY(desk.panel().list().isEmpty());
        QVERIFY(target->text().contains("Inbox"));
    }
    void theSwitcherFindsAndOpensLists() {
        Desk desk;
        auto &store = desk.hub.store();
        const auto kitchen = store.create("Sổ Bếp"), dang = store.create("Đặng");
        store.create("blog");
        desk.hub.open();
        desk.openSwitcher();
        QVERIFY(desk.switcher()->isVisible());
        QCOMPARE(QApplication::activePopupWidget(), desk.switcher()); // So a click outside it does not close the panel.
        QTest::keyClick(desk.search(), Qt::Key_Escape);
        QVERIFY(!desk.switcher()->isVisible());
        QVERIFY(desk.panel().isVisible());
        desk.openSwitcher();
        QTest::keyClicks(desk.search(), "so bep");
        QCOMPARE(desk.offered(), QStringList({"Sổ Bếp"}));
        desk.search()->setText("dang");
        QCOMPARE(desk.offered(), QStringList({"Đặng"}));
        QTest::keyClick(desk.search(), Qt::Key_Return);
        QCOMPARE(desk.panel().list(), dang);
        desk.openSwitcher();
        QTest::keyClick(desk.search(), Qt::Key_Return); // The overview is first.
        QVERIFY(desk.panel().list().isEmpty());
        desk.openSwitcher();
        QVERIFY(desk.offered().indexOf("Đặng") < desk.offered().indexOf("blog")); // Recently opened.
        QTest::keyClick(desk.search(), Qt::Key_Down);
        QTest::keyClick(desk.search(), Qt::Key_Return);
        QCOMPARE(desk.panel().list(), dang);
        desk.openSwitcher();
        desk.search()->setText("xyz");
        QCOMPARE(desk.offered(), QStringList({"Nothing found", "+ Create list “xyz”"}));
        QTest::keyClick(desk.search(), Qt::Key_Return);
        QCOMPARE(desk.panel().list(), QString("xyz"));
        Q_UNUSED(kitchen)
    }
    void ctrlKOpensTheSwitcherFromTheTextBoxes() {
        Desk desk;
        desk.hub.open();
        for (const char *name : {"todoAdd", "todoMarkdown"}) {
            if (QByteArray(name) == "todoMarkdown") {
                desk.panel().showList(todo::Store::inbox);
                desk.panel().findChildren<QPushButton *>("tab").value(1)->click();
            }
            auto *box = desk.part<QPlainTextEdit>(name);
            box->setFocus();
            QVERIFY(QTest::qWaitFor([&] { return box->hasFocus(); }));
            QTest::keyClick(box, Qt::Key_K, Qt::ControlModifier);
            QVERIFY2(desk.switcher()->isVisible(), name);
            QTest::keyClick(desk.search(), Qt::Key_Escape);
        }
    }
    void theBannerStaysThroughAnotherPage() {
        Desk desk;
        desk.hub.open();
        auto *banner = desk.part<QLabel>("todoBanner");
        QVERIFY(banner->isVisible());
        desk.openSwitcher();
        desk.search()->setText("");
        auto *rows = desk.panel().findChild<QListWidget *>("todoSwitchRows");
        rows->setCurrentRow(rows->count() - 1); // New list…
        QTest::keyClick(desk.search(), Qt::Key_Return);
        QVERIFY(desk.part<QLineEdit>("todoName")->isVisible());
        desk.hub.reload();
        QTest::keyClick(desk.part<QLineEdit>("todoName"), Qt::Key_Escape);
        QVERIFY(banner->isVisible());
    }
    void theRowMenuChangesTheTaskWhereItStands() {
        Desk desk;
        writeFile(desk.inbox(), "## Now\n- [ ] call @2026-12-13 16:00\n  a note\n- [ ] other\n\n## Next\n- [ ] later\n");
        desk.hub.open();
        desk.choose("call", "todoDueTomorrow");
        QVERIFY(readFile(desk.inbox()).contains("- [ ] call @2026-12-14 16:00\n  a note\n"));
        desk.choose("call", "todoDueToday"); // 14:00 now, so the time is still ahead.
        QVERIFY(readFile(desk.inbox()).contains("- [ ] call @2026-12-13 16:00\n"));
        desk.choose("call", "todoDueNone");
        QVERIFY(readFile(desk.inbox()).contains("- [ ] call\n"));
        desk.choose("call", "todoDueWeek");
        QVERIFY(readFile(desk.inbox()).contains("- [ ] call @2026-12-20\n"));
        desk.choose("call", "todoImportant");
        QVERIFY(readFile(desk.inbox()).contains("- [ ] call ! @2026-12-20\n"));
        desk.choose("call", "todoImportant");
        QVERIFY(readFile(desk.inbox()).contains("- [ ] call @2026-12-20\n"));
        desk.choose("call", [](QMenu &menu) { menu.findChild<QAction *>("todoGroup")->trigger(); });
        QCOMPARE(readFile(desk.inbox()), QByteArray("## Now\n- [ ] other\n\n## Next\n- [ ] later\n- [ ] call @2026-12-20\n  a note\n"));
        desk.choose("other", "todoDelete");
        QVERIFY(!readFile(desk.inbox()).contains("other"));
        desk.panel().undo();
        QVERIFY(readFile(desk.inbox()).contains("other"));
        desk.choose("later", "todoOpenList");
        QCOMPARE(desk.panel().list(), QString(todo::Store::inbox));
        QCOMPARE(desk.tree()->currentItem()->text(0), QString("later"));
        // On a list's own page there is nothing to open.
        desk.choose("later", [](QMenu &menu) { QVERIFY(!menu.findChild<QAction *>("todoOpenList")); });
    }
    void theRowMenuMovesATaskToAnotherList() {
        Desk desk;
        const auto list = desk.hub.store().create("web");
        writeFile(desk.inbox(), "## Now\n- [ ] a\n- [ ] b\n");
        desk.hub.reload();
        desk.hub.open();
        desk.choose("a", [&](QMenu &menu) {
            for (auto *action : menu.findChildren<QAction *>("todoList"))
                if (action->data().toString() == list) action->trigger();
        });
        QVERIFY(!readFile(desk.inbox()).contains("- [ ] a"));
        QCOMPARE(desk.under("web"), QStringList({"a"}));
        QCOMPARE(desk.part<QLabel>("todoStatus")->text(), QString("Moved to web"));
        desk.panel().undo();
        QVERIFY(readFile(desk.inbox()).contains("- [ ] a"));
    }
    void aListHasAShortcutOfItsOwn() {
        Desk desk;
        const auto list = desk.hub.store().create("web");
        desk.hub.command("open:" + list);
        QVERIFY(desk.panel().isVisible());
        QCOMPARE(desk.panel().list(), list);
        desk.hub.command("open:inbox"); // Another one: the panel stays and changes list.
        QVERIFY(desk.panel().isVisible());
        QCOMPARE(desk.panel().list(), QString("inbox"));
        desk.hub.command("open:inbox");
        QVERIFY(!desk.panel().isVisible());
        desk.hub.command("open:gone");
        QVERIFY(!desk.panel().isVisible());
    }
    void emptyingEveryListIsItsOwnMoment() {
        Desk desk;
        QStringList cleared;
        desk.hub.cleared = [&](const QString &remark) { cleared << remark; };
        const auto list = desk.hub.store().create("web");
        writeFile(desk.inbox(), "- [ ] a\n");
        writeFile(desk.hub.store().path(list), "- [ ] b\n");
        desk.hub.reload();
        desk.hub.open();
        desk.press("a", Qt::Key_Space);
        QCOMPARE(desk.remarks.size(), 1);
        QVERIFY(cleared.isEmpty());
        desk.press("b", Qt::Key_Space); // Within the ten seconds that would hold a second tick back.
        QCOMPARE(cleared.size(), 1);
        QCOMPARE(desk.remarks.size(), 1);
    }
    void theRightButtonAndTheDotsOpenTheMenu() {
        Desk desk;
        writeFile(desk.inbox(), "- [ ] a\n");
        desk.hub.open();
        const auto rect = desk.tree()->visualItemRect(desk.row("a"));
        for (const bool right : {false, true}) {
            bool opened = false;
            QTimer timer;
            QObject::connect(&timer, &QTimer::timeout, [&] {
                auto *menu = qobject_cast<QMenu *>(QApplication::activePopupWidget());
                if (!menu) return;
                opened = menu->objectName() == "todoRowMenu";
                menu->close();
            });
            timer.start(5);
            const QPoint dots(rect.right() - 10, rect.top() + 8);
            if (right) {
                QContextMenuEvent event(QContextMenuEvent::Mouse, rect.center(), desk.tree()->viewport()->mapToGlobal(rect.center()));
                QCoreApplication::sendEvent(desk.tree()->viewport(), &event);
            } else QTest::mouseClick(desk.tree()->viewport(), Qt::LeftButton, {}, dots);
            QTRY_VERIFY2(opened, right ? "right button" : "dots");
            QCoreApplication::processEvents();
        }
    }
    void onlyWhatNeedsAttentionCanBeShown() {
        Desk desk;
        writeFile(desk.inbox(), "- [ ] calm\n");
        desk.hub.open();
        QVERIFY(!desk.filter("urgent")->isVisible());
        writeFile(desk.inbox(), "- [ ] calm\n- [ ] late @2026-12-01\n- [ ] key !\n");
        desk.hub.reload();
        QVERIFY(desk.filter("urgent")->isVisible());
        QCOMPARE(desk.filter("urgent")->text(), QString("Needs attention 2"));
        QCOMPARE(desk.filter("all")->text(), QString("All 3"));
        desk.filter("urgent")->click();
        QVERIFY(!desk.row("calm") && desk.row("late") && desk.row("key"));
        desk.add("plain"); // It would be hidden, so everything shows again.
        QVERIFY(desk.row("plain") && desk.row("calm"));
        desk.filter("urgent")->click();
        desk.reopen(1000);
        QVERIFY(!desk.row("calm")); // Remembered while the app runs.
        desk.press("late", Qt::Key_Space);
        desk.press("key", Qt::Key_Space);
        QVERIFY(!desk.filter("urgent")->isVisible());
        QVERIFY(desk.row("calm"));
    }
    void untickingIsNoticed() {
        Desk desk;
        int stumbles = 0;
        desk.hub.stumble = [&] { ++stumbles; };
        writeFile(desk.inbox(), "- [ ] a\n- [ ] b\n");
        desk.hub.open();
        desk.press("a", Qt::Key_Space);
        QCOMPARE(desk.remarks.size(), 1);
        desk.panel().undo();
        QCOMPARE(stumbles, 1);
        desk.press("a", Qt::Key_Space); // Ticked again straight away: it celebrates again.
        QCOMPARE(desk.remarks.size(), 2);
        desk.panel().undo();
        QCOMPARE(stumbles, 2);
        desk.add("c"); // Undoing an addition unticks nothing.
        desk.panel().undo();
        QCOMPARE(stumbles, 2);
        desk.openList();
        desk.press("a", Qt::Key_Space);
        desk.now += 20000;
        auto *done = desk.row("Done");
        done->setExpanded(true);
        desk.press("a", Qt::Key_Space);
        QCOMPARE(stumbles, 3);
        // Dragging into Done and out again does the same as the box.
        const auto drag = [&](const QString &title, const QString &onto) {
            emit desk.tree()->moved(desk.row(title), desk.row(onto), true);
            QCoreApplication::processEvents();
        };
        desk.now += 20000;
        const auto remarked = desk.remarks.size();
        drag("b", "Done");
        QCOMPARE(desk.remarks.size(), remarked + 1);
        desk.row("Done")->setExpanded(true);
        drag("b", "a");
        QCOMPARE(stumbles, 4);
    }
    void theLoadIsAnnouncedOnceForEachLevel() {
        Desk desk;
        int announced = 0;
        desk.hub.overload = [&] { ++announced; };
        const auto fill = [&](int count) {
            QByteArray file = "## Now\n";
            for (int i = 0; i < count; ++i) file += "- [ ] task " + QByteArray::number(i) + "\n";
            writeFile(desk.inbox(), file);
            desk.hub.reload();
        };
        fill(20); // Already past it on start-up, or changed outside: nothing.
        desk.hub.open();
        desk.add("more");
        QCOMPARE(announced, 0);
        fill(14);
        desk.add("fifteenth");
        QCOMPARE(announced, 1);
        fill(14);
        desk.add("again"); // Once a day.
        QCOMPARE(announced, 1);
        fill(29);
        desk.add("thirtieth");
        QCOMPARE(announced, 2);
        desk.wall = desk.wall.addDays(1);
        fill(14);
        desk.add("next day");
        QCOMPARE(announced, 3);
    }
    void thePetStumblesWhenATaskComesBack() {
        PetWindow window(nullptr, {}, false);
        window.show();
        Monitor monitor(window);
        auto &player = window.player();
        monitor.todoUndone(); // VPet maps no pool of its own: the state of the error cue.
        QCOMPARE(player.requestedState(), player.stateFor("error"));
        monitor.todoDone("All done!"); // The latest of the two shows.
        QVERIFY(player.requestedState() != player.stateFor("error"));
        monitor.todoUndone();
        QCOMPARE(player.requestedState(), player.stateFor("error"));
    }
    void thePetStartlesAtAHeavyLoad() {
        PetWindow window(nullptr, {}, false);
        window.show();
        Monitor monitor(window);
        monitor.todoHeavy();
        QCOMPARE(window.player().requestedState(), QString("startled"));
    }
    void recentListsOutliveTheApp() {
        Desk desk;
        auto &store = desk.hub.store();
        for (const auto *name : {"a", "b", "c", "d"}) store.create(name);
        desk.hub.open();
        for (const auto *name : {"a", "b", "c", "d"}) desk.panel().showList(name);
        const auto folder = desk.temp.path() + "/todo";
        QCOMPARE(todo::recentLists(store), QStringList({"d", "c", "b"}));
        store.remove("c");
        TodoHub again(desk.window, folder);
        QCOMPARE(todo::recentLists(again.store()), QStringList({"d", "b"}));
        // The reminders' state is kept beside it.
        todo::Schedule schedule(folder);
        schedule.setMorningShown(desk.wall.date());
        QCOMPARE(todo::recentLists(again.store()), QStringList({"d", "b"}));
    }
    void theStripLinksAFolderToAList() {
        Desk desk;
        const auto api = desk.root() + "/api";
        QDir().mkpath(api);
        desk.hub.store().create("services");
        desk.session(api, "session_start");
        desk.hub.open();
        QTimer::singleShot(100, this, [] {
            auto *menu = qobject_cast<QMenu *>(QApplication::activePopupWidget());
            QVERIFY(menu);
            menu->setActiveAction(menu->actions().value(0));
            QTest::keyClick(menu, Qt::Key_Return);
        });
        desk.part<QPushButton>("todoJoin")->click();
        QCOMPARE(desk.hub.store().match(api), QString("services"));
        QCOMPARE(desk.panel().list(), QString("services"));
    }
    void aReminderOpensTheOverviewOnItsTask() {
        Desk desk;
        auto &store = desk.hub.store();
        const auto slug = store.create("alpha");
        store.edit(slug, [](todo::Document &d) { return d.add("other"); });
        store.edit(slug, [](todo::Document &d) { return d.add("Call @2026-12-13 15:00"); });
        desk.hub.reload(); // As the file watcher would.
        desk.openList(slug);
        desk.panel().close();
        desk.hub.showTask("todo:" + todo::DueTask{slug, "Call", {}}.key());
        QVERIFY(desk.panel().isVisible());
        QVERIFY(desk.panel().list().isEmpty());
        QCOMPARE(desk.tree()->currentItem(), desk.row("Call"));
    }
    void thePanelFitsASmallScreen() {
        Desk desk;
        desk.hub.open();
        desk.panel().place({1200, 500, 100, 100}, {{0, 0, 1366, 728}});
        QCOMPARE(desk.panel().size(), QSize(380, 520));
        desk.panel().place({1200, 300, 100, 100}, {{0, 0, 1366, 480}});
        QCOMPARE(desk.panel().height(), 456);
    }
    void aBigFolderBuildsQuickly() {
        Desk desk;
        for (int list = 0; list < 30; ++list) {
            QByteArray file = "## Now\n";
            for (int i = 0; i < 100; ++i) file += "- [ ] task " + QByteArray::number(i) + " @2026-12-20\n";
            writeFile(desk.temp.path() + "/todo/list" + QByteArray::number(list) + ".md", file);
        }
        desk.hub.open();
        desk.wall = desk.wall.addSecs(120); // Another minute: built again.
        QElapsedTimer timer;
        timer.start();
        desk.panel().reload();
        const auto took = timer.elapsed();
        qInfo("The overview of 3000 tasks took %lld ms", took);
        QVERIFY(took < 1000);
    }
    void theChipTurnsAmberWithSomethingOverdue() {
        Desk desk;
        writeFile(desk.inbox(), "- [ ] a @2026-12-13 14:30\n- [ ] b @2026-12-13\n");
        desk.hub.reload();
        QCOMPARE(desk.window.todoCount(), 2);
        QVERIFY(!desk.window.todoOverdue());
        desk.wall = QDateTime(desk.wall.date(), QTime(14, 30));
        desk.hub.due(); // The clock moving on is enough.
        QVERIFY(desk.window.todoOverdue());
    }
    void rowsAreSortedAndLabelled() {
        Desk desk;
        const QByteArray file = "## Now\n- [ ] plain\n- [ ] later @2026-12-18\n- [ ] starred !\n- [ ] today @2026-12-13 15:00\n"
                                "- [ ] late @2026-12-12\n\n## Done\n- [x] old ! @2026-12-01\n";
        writeFile(desk.inbox(), file);
        desk.openList();
        auto *group = desk.row("Now");
        QStringList shown;
        for (int i = 0; i < group->childCount(); ++i) shown << group->child(i)->text(0);
        QCOMPARE(shown, QStringList({"late", "today", "starred", "plain", "later"}));
        QCOMPARE(readFile(desk.inbox()), file); // The view sorts; the file stays.
        QCOMPARE(desk.row("late")->data(0, TodoTree::DueRole).toString(), QString("Yesterday"));
        QCOMPARE(desk.row("late")->data(0, TodoTree::UrgencyRole).toInt(), int(TodoTree::Overdue));
        QCOMPARE(desk.row("today")->data(0, TodoTree::DueRole).toString(), QString("Today 15:00"));
        QCOMPARE(desk.row("today")->data(0, TodoTree::UrgencyRole).toInt(), int(TodoTree::Today));
        QCOMPARE(desk.row("later")->data(0, TodoTree::DueRole).toString(), QString("Fri"));
        QVERIFY(desk.row("starred")->data(0, TodoTree::ImportantRole).toBool());
        desk.press("late", Qt::Key_Space);
        QVERIFY(readFile(desk.inbox()).contains("- [x] late @2026-12-12 "));
    }
    void shorthandsAreConvertedOnEntry() {
        Desk desk;
        desk.hub.open();
        desk.add("! Call Nam @2h");
        QVERIFY(readFile(desk.inbox()).contains("- [ ] Call Nam ! @2026-12-13 16:00"));
        desk.press("Call Nam", Qt::Key_F2);
        auto *editor = desk.tree()->findChild<QLineEdit *>();
        QCOMPARE(editor->text(), QString("Call Nam ! @2026-12-13 16:00")); // The tokens can be edited.
        editor->setText("Call Nam @mai");
        QTest::keyClick(editor, Qt::Key_Return);
        // The editor commits from the event loop, not always in its first turn (seen once on Windows).
        QTRY_VERIFY2(readFile(desk.inbox()).contains("- [ ] Call Nam @2026-12-14\n"), readFile(desk.inbox()).constData());
    }
    void markdownConvertsWhatWasTyped() {
        Desk desk;
        writeFile(desk.inbox(), "- [ ] came with the file @mai\n");
        desk.openList();
        desk.panel().findChildren<QPushButton *>("tab").value(1)->click();
        auto *editor = desk.part<QPlainTextEdit>("todoMarkdown");
        editor->moveCursor(QTextCursor::End);
        editor->insertPlainText("- [ ] typed @2d\n- [ ] typing @1h");
        QTRY_VERIFY(readFile(desk.inbox()).contains("- [ ] typed @2026-12-15\n"));
        // The line under the cursor may not be finished: "@1h" could become "@1h30m".
        QVERIFY(readFile(desk.inbox()).contains("- [ ] typing @1h"));
        QCOMPARE(editor->textCursor().blockNumber(), 2);
        editor->insertPlainText("30m");
        desk.panel().close();
        const auto saved = readFile(desk.inbox());
        QVERIFY2(saved.contains("- [ ] typing @2026-12-13 15:30"), saved.constData());
        QVERIFY(saved.contains("- [ ] came with the file @mai\n"));
    }
    void aDueTaskAsksUntilDone() {
        Office office;
        writeFile(office.inbox(), "- [ ] Review PR @2026-12-13 14:05\n- [ ] Other\n");
        office.start();
        office.pass(4 * 60);
        QVERIFY(!office.monitor.note().text().contains("Review PR"));
        office.pass(90);
        QVERIFY(office.monitor.note().isVisible());
        QCOMPARE(office.monitor.note().text(), QString("Review PR is due."));
        QVERIFY(office.done());
        QVERIFY(readFile(office.inbox()).contains("- [x] Review PR @2026-12-13 14:05"));
        QCOMPARE(office.remarks, QStringList({"Done! 1 to go."}));
    }
    void aDueTaskCanBeSnoozed() {
        Office office;
        writeFile(office.inbox(), "- [ ] Call @2026-12-13 14:01\n");
        office.start();
        office.pass(70);
        QCOMPARE(office.monitor.note().text(), QString("Call is due."));
        QVERIFY(office.press("noteSnooze"));
        QVERIFY(office.press("noteSnooze15"));
        QVERIFY(!office.monitor.note().isVisible());
        office.pass(14 * 60);
        QVERIFY(!office.monitor.note().isVisible());
        office.pass(90);
        QCOMPARE(office.monitor.note().text(), QString("Call is due."));
        QVERIFY(office.press("noteSnooze"));
        QVERIFY(office.press("noteSnoozeTomorrow"));
        QVERIFY(readFile(office.temp.path() + "/todo/state.json").contains("2026-12-14T14:01:00"));
        QVERIFY(readFile(office.inbox()).contains("- [ ] Call @2026-12-13 14:01")); // The task keeps its date.
    }
    void clickingTheWordsOpensTheListAndTicksNothing() {
        Office office;
        writeFile(office.inbox(), "- [ ] Call @2026-12-13 14:01\n");
        office.start();
        office.pass(70);
        QTest::mouseClick(&office.monitor.note(), Qt::LeftButton, {}, QPoint(20, 12));
        QVERIFY(office.panel().isVisible());
        QVERIFY(readFile(office.inbox()).contains("- [ ] Call"));
        office.panel().close();
        office.monitor.note().hide();
        office.pass(20 * 60);
        QVERIFY(!office.monitor.note().isVisible()); // Seen.
    }
    void aDueTaskWaitsForASessionAndFollowsTheSetting() {
        Office office;
        writeFile(office.inbox(), "- [ ] Call @2026-12-13 14:01\n- [ ] Silent @2026-12-13 14:30\n");
        office.start();
        Event event;
        event.provider = "claude"; event.session = "s"; event.kind = "attention"; event.timestamp = office.time;
        QVERIFY(office.monitor.apply(event, office.time));
        office.pass(90);
        QVERIFY(!office.monitor.note().isVisible());
        event.id = "end"; event.kind = "session_end"; event.timestamp = office.time;
        QVERIFY(office.monitor.apply(event, office.time));
        office.pass(1);
        QCOMPARE(office.monitor.note().text(), QString("Call is due."));
        office.window.setTodoReminders(false);
        office.pass(1);
        QVERIFY(!office.monitor.note().isVisible());
        office.pass(40 * 60);
        QVERIFY(!office.monitor.note().isVisible());
    }
    void theMorningLineIsSaidOnce() {
        Office office;
        writeFile(office.inbox(), "- [ ] a @2026-12-13\n- [ ] b @2026-12-13 20:00\n- [ ] c @2026-12-01\n");
        office.hub.reload();
        office.pass(1);
        QCOMPARE(office.monitor.note().text(), QString("2 tasks due today, 1 overdue."));
        office.monitor.note().hide();
        office.pass(60);
        QVERIFY(!office.monitor.note().isVisible());
        QVERIFY(office.hub.morningLine().isEmpty());
        office.wall = office.wall.addDays(1);
        office.pass(1);
        QCOMPARE(office.monitor.note().text(), QString("3 tasks overdue."));
    }
    void theMorningLineGoesWithTheClockInQuestion() {
        Office office;
        writeFile(office.inbox(), "- [ ] a @2026-12-13\n");
        office.hub.reload();
        office.window.showSettings();
        office.window.findChild<QCheckBox *>("clockInReminder")->setChecked(true);
        for (int day = 1; day <= 7; ++day) // Every day, so that the test does not depend on today.
            office.window.findChild<QCheckBox *>(QString("clockInDay%1").arg(day))->setChecked(true);
        office.pass(1);
        QVERIFY(office.monitor.note().isVisible());
        QCOMPARE(office.monitor.note().text(), QString("Have you clocked in today?\n1 task due today."));
        QVERIFY(office.done());
        office.monitor.note().hide();
        office.pass(60);
        QVERIFY(!office.monitor.note().text().startsWith("1 task"));
        QVERIFY(office.hub.morningLine().isEmpty()); // Counted as said.
    }
    void aNoteShowsItsPicturesLargeAndOpensThemOutside() {
        Desk desk;
        QDir().mkpath(desk.temp.path() + "/todo/images/inbox");
        QImage image(1600, 800, QImage::Format_ARGB32); image.fill(Qt::red);
        const auto file = desk.temp.path() + "/todo/images/inbox/a-1.png";
        QVERIFY(image.save(file));
        writeFile(desk.inbox(), "- [ ] a\n  words\n  ![](images/inbox/a-1.png)\n- [ ] b\n  words\n");
        desk.hub.open();
        QStringList opened;
        desk.panel().openFile = [&](const QString &path) { opened << path; };
        const auto usual = desk.panel().size();
        desk.press("a", Qt::Key_Right);
        QVERIFY(desk.panel().width() > usual.width()); // Room to see it.
        auto *view = desk.part<QTextBrowser>("todoNoteView");
        QVERIFY(!desk.part<QScrollArea>("todoNotePictures")->isVisible()); // No thumbnails beside the picture itself.
        const auto pictureAt = [&] {
            for (int y = 2; y < view->viewport()->height(); y += 4)
                if (view->anchorAt({view->viewport()->width() / 2, y}).startsWith("picture:")) return QPoint(view->viewport()->width() / 2, y);
            return QPoint();
        };
        QTRY_VERIFY(!pictureAt().isNull());
        // As wide as the page, not a thumbnail.
        QVERIFY(view->anchorAt(pictureAt() + QPoint(view->viewport()->width() / 2 - 20, 20)).startsWith("picture:"));
        QTest::mouseClick(view->viewport(), Qt::LeftButton, {}, pictureAt() + QPoint(0, 8));
        QCOMPARE(opened, QStringList{file});
        QCoreApplication::processEvents();
        QVERIFY(view->isVisible()); // A picture is opened, not edited.
        desk.part<QPushButton>("todoNoteEdit")->click();
        QVERIFY(desk.part<QScrollArea>("todoNotePictures")->isVisible());
        desk.panel().findChild<QToolButton *>("todoThumbnail")->click();
        QCOMPARE(opened.size(), 2);
        desk.part<QPushButton>("todoNoteBack")->click();
        QCOMPARE(desk.panel().size(), usual);
        desk.press("b", Qt::Key_Right);
        QCOMPARE(desk.panel().size(), usual); // Words alone need no more.
        // Resizing while the pictures are about as tall as the page settles (the scrollbar coming and going).
        desk.part<QPushButton>("todoNoteBack")->click();
        desk.press("a", Qt::Key_Right);
        for (int height = 380; height <= 700; height += 20)
            for (int width : {340, 520, 420}) {
                desk.panel().setFixedSize(width, height);
                QCoreApplication::processEvents();
            }
        QTRY_VERIFY(view->document()->toHtml().contains("picture:0"));
    }
    void rowsShowWhatTheNoteHolds() {
        Desk desk;
        writeFile(desk.inbox(), "- [ ] bare\n- [ ] words\n  Seen on **staging**, see [the log](http://x)\n  and more\n"
                                "- [ ] pictured\n  ![](images/inbox/a-1.png)\n"
                                "- [ ] both\n  ![](images/inbox/a-1.png)\n  ![](<images/inbox/b 1.png>)\n  # Steps\n");
        desk.hub.open();
        const auto said = [&](const char *title) { return desk.row(title)->data(0, TodoTree::PreviewRole).toString(); };
        const auto count = [&](const char *title) { return desk.row(title)->data(0, TodoTree::PicturesRole).toInt(); };
        QCOMPARE(said("bare"), QString());
        QCOMPARE(said("words"), QString("Seen on staging, see the log and more")); // Without the Markdown.
        QCOMPARE(count("words"), 0);
        QCOMPARE(said("pictured"), QString("Picture"));
        QCOMPARE(count("pictured"), 1);
        QCOMPARE(said("both"), QString("2 · Steps"));
        QCOMPARE(count("both"), 2);
        QVERIFY(desk.row("both")->data(0, Qt::AccessibleTextRole).toString().endsWith("has a note, 2 pictures"));
        const auto height = [&](const char *title) { return desk.tree()->visualItemRect(desk.row(title)).height(); };
        QVERIFY(height("words") > height("bare") + 8); // A line of its own.
        // The preview opens the note.
        const auto rect = desk.tree()->visualItemRect(desk.row("words"));
        QTest::mouseClick(desk.tree()->viewport(), Qt::LeftButton, {}, {rect.left() + 40, rect.bottom() - 8});
        QTRY_VERIFY(desk.part<QPushButton>("todoNoteBack")->isVisible());
    }
    void theAddBoxTakesDetailsPicturesAndADate() {
        Desk desk;
        desk.hub.open();
        auto *input = desk.part<QPlainTextEdit>("todoAdd");
        auto *time = desk.part<QLineEdit>("todoTime");
        auto *day = desk.part<QToolButton>("todoDate");
        auto *plus = desk.part<QPushButton>("todoAddButton");
        // Enter starts a new line; the first line is the title, the rest the note.
        QTest::keyClicks(input, "Fix header !");
        QTest::keyClick(input, Qt::Key_Return);
        QVERIFY(!readFile(desk.inbox()).contains("Fix header"));
        QTest::keyClicks(input, "On small screens.");
        QImage image(20, 20, QImage::Format_ARGB32); image.fill(Qt::red);
        auto *mime = new QMimeData; mime->setImageData(image);
        QApplication::clipboard()->setMimeData(mime);
        QTest::keyClick(input, Qt::Key_V, Qt::ControlModifier);
        QCOMPARE(desk.panel().findChildren<QToolButton *>("todoPending").size(), 1);
        QVERIFY(!QFileInfo::exists(desk.temp.path() + "/todo/images")); // Not filed before the task is added.
        // The draft outlives the panel closing, as it does when the user goes to take a screenshot.
        desk.panel().close();
        desk.hub.open();
        QVERIFY(input->toPlainText().startsWith("Fix header"));
        day->menu()->actions().value(1)->trigger(); // Tomorrow.
        QVERIFY(day->text().startsWith("Tomorrow"));
        time->setText("3pm");
        plus->click();
        QCOMPARE(readFile(desk.inbox()),
                 QByteArray("## Now\n- [ ] Fix header ! @2026-12-14 15:00\n  On small screens.\n  ![](images/inbox/fix-header-1.png)\n\n## Next\n"));
        QVERIFY(QFileInfo::exists(desk.temp.path() + "/todo/images/inbox/fix-header-1.png"));
        QVERIFY(input->toPlainText().isEmpty());
        QVERIFY(time->text().isEmpty());
        QVERIFY(day->text().startsWith("Date"));
        QVERIFY(desk.panel().findChildren<QToolButton *>("todoPending").isEmpty() || !desk.part<QScrollArea>("todoAddPictures")->isVisible());
        // Undo takes the task and its picture.
        QVERIFY(desk.panel().undo());
        QVERIFY(!readFile(desk.inbox()).contains("Fix header"));
        QVERIFY(!QFileInfo::exists(desk.temp.path() + "/todo/images/inbox/fix-header-1.png"));
    }
    void theAddBoxDatesAndRefuses() {
        Desk desk;
        desk.hub.open();
        auto *input = desk.part<QPlainTextEdit>("todoAdd");
        auto *time = desk.part<QLineEdit>("todoTime");
        auto *plus = desk.part<QPushButton>("todoAddButton");
        // A time alone is its next coming; 13:00 has passed at 14:00.
        time->setText("13:00"); desk.add("past");
        time->setText("15h30"); desk.add("ahead");
        QVERIFY(readFile(desk.inbox()).contains("- [ ] past @2026-12-14 13:00\n"));
        QVERIFY(readFile(desk.inbox()).contains("- [ ] ahead @2026-12-13 15:30\n"));
        // A picked day takes the place of the one written, and keeps its time.
        desk.part<QToolButton>("todoDate")->menu()->actions().value(2)->trigger(); // In a week.
        desk.add("both @fri 9:00");
        QVERIFY(readFile(desk.inbox()).contains("- [ ] both @2026-12-20 09:00\n"));
        // Nothing is added, and nothing typed is lost, when it cannot be read.
        time->setText("soon");
        desk.add("keep me");
        QVERIFY(!readFile(desk.inbox()).contains("keep me"));
        QCOMPARE(input->toPlainText(), QString("keep me"));
        QCOMPARE(desk.part<QLabel>("todoStatus")->text(), QString("Write the time like 15:00 or 9am."));
        time->clear();
        input->clear();
        plus->click(); // Empty: nothing to say.
        const auto before = readFile(desk.inbox());
        QImage image(20, 20, QImage::Format_ARGB32); image.fill(Qt::red);
        QMimeData files; QVERIFY(image.save(desk.temp.path() + "/shot.png")); files.setUrls({QUrl::fromLocalFile(desk.temp.path() + "/shot.png")});
        auto *composer = input->parentWidget();
        QDragEnterEvent enter(QPoint(5, 5), Qt::CopyAction, &files, Qt::LeftButton, Qt::NoModifier);
        QApplication::sendEvent(composer, &enter);
        QDropEvent drop(QPointF(5, 5), Qt::CopyAction, &files, Qt::LeftButton, Qt::NoModifier);
        QApplication::sendEvent(composer, &drop);
        QCOMPARE(desk.panel().findChildren<QToolButton *>("todoPending").size(), 1);
        plus->click();
        QCOMPARE(readFile(desk.inbox()), before); // A picture alone has no title.
        QCOMPARE(desk.part<QLabel>("todoStatus")->text(), QString("Write what the task is first."));
        desk.panel().findChild<QToolButton *>("todoPending")->click();
        QTRY_VERIFY(!desk.part<QScrollArea>("todoAddPictures")->isVisible());
    }
    void aClickBesideTheTitleOpensTheNote() {
        Desk desk;
        writeFile(desk.inbox(), "- [ ] a\n  Some **bold** words.\n  <b>raw</b>\n- [ ] b\n");
        desk.hub.open();
        const auto click = [&](const QString &title) {
            const auto row = desk.tree()->visualItemRect(desk.row(title));
            QTest::mouseClick(desk.tree()->viewport(), Qt::LeftButton, {}, QPoint(row.right() - 40, row.center().y()));
            QCoreApplication::processEvents();
        };
        click("a");
        auto *view = desk.part<QTextBrowser>("todoNoteView");
        auto *editor = desk.part<QPlainTextEdit>("todoNoteText");
        QVERIFY(view->isVisible());
        QVERIFY(!editor->isVisible());
        QVERIFY(view->toPlainText().contains("Some bold words."));
        QVERIFY(view->toPlainText().contains("<b>raw</b>")); // Shown as written, not as HTML.
        QCOMPARE(desk.part<QLabel>("todoNoteTitle")->text(), QString("a"));
        // A click on the words edits them; typing saves by itself.
        QTest::mouseClick(view->viewport(), Qt::LeftButton, {}, QPoint(10, 10));
        QTRY_VERIFY(editor->isVisible());
        editor->moveCursor(QTextCursor::End);
        editor->insertPlainText("\nmore");
        QTRY_VERIFY(readFile(desk.inbox()).contains("  <b>raw</b>\n  more\n- [ ] b\n"));
        QTest::keyClick(editor, Qt::Key_Escape); // Back to the list, not closed.
        QVERIFY(desk.panel().isVisible());
        QVERIFY(desk.tree()->isVisible());
        // A task without one opens ready to type, and Back saves at once.
        click("b");
        QVERIFY(editor->isVisible());
        QVERIFY(editor->toPlainText().isEmpty());
        editor->insertPlainText("new note");
        desk.part<QPushButton>("todoNoteBack")->click();
        QVERIFY(readFile(desk.inbox()).endsWith("- [ ] b\n  new note\n"));
        desk.press("a", Qt::Key_Right); // And from the keyboard.
        QVERIFY(view->isVisible());
    }
    void aNoteStaysThroughReopeningAndOutsideChanges() {
        Desk desk;
        writeFile(desk.inbox(), "- [ ] a\n  one\n");
        desk.hub.open();
        desk.press("a", Qt::Key_Right);
        desk.panel().close();
        desk.hub.open();
        auto *view = desk.part<QTextBrowser>("todoNoteView");
        QVERIFY(view->isVisible());
        writeFile(desk.inbox(), "- [ ] a\n  two\n");
        desk.hub.reload();
        QVERIFY(view->toPlainText().contains("two"));
        // Typed words are not written over a change made elsewhere.
        desk.part<QPushButton>("todoNoteEdit")->click();
        auto *editor = desk.part<QPlainTextEdit>("todoNoteText");
        editor->insertPlainText(" mine");
        writeFile(desk.inbox(), "- [ ] a\n  theirs\n");
        desk.part<QPushButton>("todoNoteBack")->click();
        QVERIFY(editor->isVisible());
        QCOMPARE(desk.part<QLabel>("todoStatus")->text(), QString("Changed outside Agent Pet"));
        desk.part<QPushButton>("todoOtherAction")->click(); // Keep mine.
        QCOMPARE(readFile(desk.inbox()), QByteArray("- [ ] a\n  two mine\n"));
        // A task that vanished takes its typed words to the archive.
        editor->insertPlainText(" still");
        writeFile(desk.inbox(), "- [ ] other\n");
        desk.hub.reload();
        QVERIFY(desk.tree()->isVisible());
        QVERIFY(readFile(desk.temp.path() + "/todo/archive/inbox-unsaved.md").contains("two mine still"));
        QCOMPARE(readFile(desk.inbox()), QByteArray("- [ ] other\n"));
    }
    void picturesArePastedAndDropped() {
        Desk desk;
        writeFile(desk.inbox(), "- [ ] Fix header\n");
        desk.hub.open();
        QImage image(3000, 1000, QImage::Format_ARGB32);
        image.fill(Qt::red);
        auto *mime = new QMimeData; mime->setImageData(image);
        QApplication::clipboard()->setMimeData(mime);
        desk.press("Fix header", Qt::Key_Right);
        auto *editor = desk.part<QPlainTextEdit>("todoNoteText");
        QTest::keyClick(editor, Qt::Key_V, Qt::ControlModifier);
        const auto first = desk.temp.path() + "/todo/images/inbox/fix-header-1.png";
        QCOMPARE(QImage(first).size(), QSize(2560, 853)); // Scaled down to file.
        QCOMPARE(editor->toPlainText(), QString("![](images/inbox/fix-header-1.png)"));
        QCOMPARE(desk.panel().findChildren<QToolButton *>("todoThumbnail").size(), 1);
        desk.part<QPushButton>("todoNoteBack")->click();
        QCOMPARE(readFile(desk.inbox()), QByteArray("- [ ] Fix header\n  ![](images/inbox/fix-header-1.png)\n"));
        // Onto the row: to the end of the note, and Undo takes the file back too.
        QFile::copy(first, desk.temp.path() + "/shot.png");
        QMimeData files; files.setUrls({QUrl::fromLocalFile(desk.temp.path() + "/shot.png")});
        const auto at = desk.tree()->visualItemRect(desk.row("Fix header")).center();
        QDragEnterEvent enter(at, Qt::CopyAction, &files, Qt::LeftButton, Qt::NoModifier);
        QApplication::sendEvent(desk.tree()->viewport(), &enter);
        QVERIFY(enter.isAccepted());
        QDropEvent drop(at, Qt::CopyAction, &files, Qt::LeftButton, Qt::NoModifier);
        QApplication::sendEvent(desk.tree()->viewport(), &drop);
        const auto second = desk.temp.path() + "/todo/images/inbox/fix-header-2.png";
        QTRY_VERIFY(QFileInfo::exists(second));
        QTRY_VERIFY(readFile(desk.inbox()).contains("fix-header-1.png)\n  ![](images/inbox/fix-header-2.png)\n"));
        QVERIFY(desk.panel().undo());
        QVERIFY(!QFileInfo::exists(second));
        QVERIFY(!readFile(desk.inbox()).contains("fix-header-2"));
        // Pasted on the selected row, or while reading the note.
        auto *again = new QMimeData; again->setImageData(image);
        QApplication::clipboard()->setMimeData(again);
        desk.tree()->setCurrentItem(desk.row("Fix header"));
        QTest::keyClick(desk.tree(), Qt::Key_V, Qt::ControlModifier);
        QTRY_VERIFY(readFile(desk.inbox()).contains("fix-header-2.png"));
        desk.press("Fix header", Qt::Key_Right);
        QTest::keyClick(desk.part<QTextBrowser>("todoNoteView"), Qt::Key_V, Qt::ControlModifier);
        desk.part<QPushButton>("todoNoteBack")->click();
        QVERIFY(readFile(desk.inbox()).contains("fix-header-3.png"));
        // Deleting the task takes its pictures.
        desk.press("Fix header", Qt::Key_Delete);
        QVERIFY(!QFileInfo::exists(first));
    }
    void theMarkdownViewTakesPicturesToo() {
        Desk desk;
        writeFile(desk.inbox(), "- [ ] Fix header\n- [ ] other\n");
        desk.openList();
        desk.panel().findChildren<QPushButton *>("tab").value(1)->click();
        QImage image(20, 20, QImage::Format_ARGB32); image.fill(Qt::blue);
        auto *mime = new QMimeData; mime->setImageData(image);
        QApplication::clipboard()->setMimeData(mime);
        auto *editor = desk.part<QPlainTextEdit>("todoMarkdown");
        editor->moveCursor(QTextCursor::Start);
        editor->paste();
        desk.panel().close();
        QCOMPARE(readFile(desk.inbox()), QByteArray("- [ ] Fix header\n  ![](images/inbox/fix-header-1.png)\n- [ ] other\n"));
        // Words with a picture of themselves stay words.
        auto *cells = new QMimeData; cells->setImageData(image); cells->setText("A1\tB1");
        QVERIFY(!hasPictures(cells));
        delete cells;
    }
    void picturesOutsideTheFolderAreNotRead() {
        Desk desk;
        QImage image(20, 20, QImage::Format_ARGB32); image.fill(Qt::blue);
        QVERIFY(image.save(desk.temp.path() + "/secret.png"));
        writeFile(desk.inbox(), "- [ ] a\n  ![](images/../../secret.png)\n  ![](" + desk.temp.path().toUtf8() + "/secret.png)\n");
        desk.hub.open();
        desk.press("a", Qt::Key_Right);
        QVERIFY(desk.panel().findChildren<QToolButton *>("todoThumbnail").isEmpty());
        QVERIFY(desk.part<QTextBrowser>("todoNoteView")->toPlainText().contains("secret.png"));
    }
    void thePetSaysTheRemarkAndKeepsQuietForASessionThatNeedsTheUser() {
        PetWindow window(nullptr, {}, false);
        window.show();
        Monitor monitor(window);
        monitor.todoDone("All done!");
        QVERIFY(monitor.note().isVisible());
        monitor.note().hide();
        Event event;
        event.provider = "claude"; event.session = "s"; event.kind = "attention";
        event.timestamp = QDateTime::currentMSecsSinceEpoch();
        QVERIFY(monitor.apply(event, event.timestamp));
        monitor.note().hide();
        monitor.todoDone("All done!");
        QVERIFY(!monitor.note().isVisible());
    }
};
int main(int argc, char **argv) {
    QApplication app(argc, argv);
    TodoUiTests tests;
    return QTest::qExec(&tests, argc, argv);
}
#include "todo_ui_tests.moc"
