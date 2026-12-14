#include "desktop/monitor.h"
#include "desktop/pet_window.h"
#include "desktop/todo_note.h"
#include "desktop/todos.h"
#include <QApplication>
#include <QCheckBox>
#include <QClipboard>
#include <QDragEnterEvent>
#include <QLabel>
#include <QMenu>
#include <QMimeData>
#include <QScrollArea>
#include <QTextBrowser>
#include <QToolButton>
#include <QDir>
#include <QFile>
#include <QLabel>
#include <QLineEdit>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QTemporaryDir>
#include <QTest>
#include <QToolButton>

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
                         [this] { hub.morningSaid(); }};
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
        QCOMPARE(desk.window.todoCount(), 0);
        desk.hub.open();
        QVERIFY(desk.panel().asking());
        desk.part<QPushButton>("todoNotNow")->click();
        QVERIFY(!desk.panel().asking());
        desk.panel().close();
        desk.now += 1000;
        desk.hub.open();
        QVERIFY(!desk.panel().asking()); // Not until its next session.
        desk.panel().close();
        desk.session(api, "session_start");
        desk.hub.open();
        QVERIFY(desk.panel().asking());
        auto *create = desk.part<QPushButton>("todoCreate");
        QVERIFY(create->text().contains("api"));
        create->click();
        QCOMPARE(desk.panel().list(), QString("api"));
        QCOMPARE(desk.hub.store().match(api), QString("api"));
        desk.add("From the project");
        QCOMPARE(desk.window.todoCount(), 1);
    }
    void theListFollowsTheLatestPrompt() {
        Desk desk;
        const auto a = desk.root() + "/a", b = desk.root() + "/b";
        QDir().mkpath(a); QDir().mkpath(b);
        auto &store = desk.hub.store();
        store.create("a", todo::inspect(a));
        store.create("b", todo::inspect(b));
        store.edit("b", [](todo::Document &d) { return d.add("x"); });
        desk.session(a);
        QCOMPARE(desk.window.todoCount(), 0);
        desk.session(b);
        QCOMPARE(desk.window.todoCount(), 1);
        desk.session(a, "tool_start"); // Another session working does not steal the list.
        QCOMPARE(desk.window.todoCount(), 1);
        desk.hub.open();
        QCOMPARE(desk.panel().list(), QString("b"));
    }
    void aPickedListSurvivesAReload() {
        Desk desk;
        const auto a = desk.root() + "/a";
        QDir().mkpath(a);
        desk.hub.store().create("a", todo::inspect(a));
        desk.session(a);
        desk.hub.open();
        desk.panel().showList(todo::Store::inbox);
        desk.add("loose");
        desk.panel().close();
        desk.hub.reload(); // As the file watcher does after the add.
        QCOMPARE(desk.window.todoCount(), 1);
        desk.hub.store().remove("a");
        desk.hub.reload();
        QCOMPARE(desk.window.todoCount(), 0); // Its project has no list any more.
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
        desk.hub.open();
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
        desk.hub.open();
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
        desk.hub.open();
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
        desk.hub.open();
        desk.panel().findChildren<QPushButton *>("tab").value(1)->click();
        auto *editor = desk.part<QPlainTextEdit>("todoMarkdown");
        editor->setPlainText("- [ ] mine\n");
        writeFile(desk.inbox(), "- [ ] theirs\n");
        QVERIFY(!desk.panel().flush());
        QCOMPARE(readFile(desk.inbox()), QByteArray("- [ ] theirs\n"));
        QVERIFY(!desk.panel().showList(TodoPanel::allLists)); // The text stays until it is decided.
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
    void allListsShowsOpenTasks() {
        Desk desk;
        auto &store = desk.hub.store();
        const auto slug = store.create("alpha");
        store.edit(slug, [](todo::Document &d) { return d.add("in alpha"); });
        store.edit(todo::Store::inbox, [](todo::Document &d) { return d.add("in inbox"); });
        desk.hub.open();
        desk.panel().showList(TodoPanel::allLists);
        QVERIFY(desk.row("in alpha"));
        QVERIFY(desk.row("in inbox"));
        QCOMPARE(desk.window.todoCount(), 2);
        desk.press("in alpha", Qt::Key_Space);
        QCOMPARE(store.load(slug).openCount(), 0);
        QVERIFY(!desk.row("in alpha"));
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
        desk.hub.open();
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
        QCoreApplication::processEvents();
        QVERIFY(readFile(desk.inbox()).contains("- [ ] Call Nam @2026-12-14\n"));
    }
    void markdownConvertsWhatWasTyped() {
        Desk desk;
        writeFile(desk.inbox(), "- [ ] came with the file @mai\n");
        desk.hub.open();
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
        desk.hub.open();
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
