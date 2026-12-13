#include "desktop/monitor.h"
#include "desktop/pet_window.h"
#include "desktop/todos.h"
#include <QApplication>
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
    TodoHub hub;
    Desk() : hub(window, temp.path() + "/todo") {
        hub.clock = [this] { return now; };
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
        auto *field = part<QLineEdit>("todoAdd");
        field->setText(title);
        QTest::keyClick(field, Qt::Key_Return);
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
        QTest::keyClick(desk.part<QLineEdit>("todoAdd"), Qt::Key_Escape);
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
        QCOMPARE(desk.part<QLineEdit>("todoAdd")->text(), QString("n"));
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
