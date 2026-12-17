#include "todo/schedule.h"
#include "todo/store.h"
#include <QTimeZone>
#ifdef PET_TEST_NATIVE
#include "ipc/local.h"
#include <QProcess>
#endif
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QTemporaryDir>
#include <QTest>

using pet::todo::Document;
using pet::todo::Store;

namespace {
const QDate day(2026, 12, 13);
void writeFile(const QString &path, const QByteArray &data) {
    QDir().mkpath(QFileInfo(path).absolutePath());
    QFile file(path);
    QVERIFY(file.open(QIODevice::WriteOnly));
    file.write(data);
}
QByteArray readFile(const QString &path) {
    QFile file(path);
    return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
}
int lineOf(const Document &document, const QString &title) {
    for (const auto &group : document.groups())
        for (const auto &task : group.tasks)
            if (task.title == title) return task.line;
    return -1;
}
QStringList titles(const Document &document, const QString &group) {
    QStringList found;
    for (const auto &g : document.groups())
        if (g.name == group)
            for (const auto &task : g.tasks) found << task.title;
    return found;
}
// A repository as git lays it out, without running git.
void repository(const QString &root, const QString &origin) {
    writeFile(root + "/.git/config", origin.isEmpty() ? QByteArray("[core]\n\tbare = false\n")
              : ("[remote \"upstream\"]\n\turl = https://example.com/other/thing\n[remote \"origin\"]\n\turl = " + origin + "\n").toUtf8());
}
}

class TodoTests : public QObject {
    Q_OBJECT
private slots:
    void searchesIgnoreCaseAndAccents() {
        QCOMPARE(pet::todo::foldForSearch("Sổ Bếp"), QString("so bep"));
        QCOMPARE(pet::todo::foldForSearch("ĐẶNG đường"), QString("dang duong"));
        QCOMPARE(pet::todo::foldForSearch("web-shop"), QString("web-shop"));
    }
    void onlyWholeWordsAreTokens_data() {
        QTest::addColumn<QString>("text"); QTest::addColumn<QString>("title");
        QTest::addColumn<bool>("important"); QTest::addColumn<QString>("due");
        QTest::newRow("both") << "Review PR ! @2026-12-13 15:00" << "Review PR" << true << "@2026-12-13 15:00";
        QTest::newRow("anywhere") << "! @2026-12-18 Release  notes" << "Release  notes" << true << "@2026-12-18";
        QTest::newRow("exclaim") << "Fix!" << "Fix!" << false << "";
        QTest::newRow("handles") << "mail me@mail.com about @nam" << "mail me@mail.com about @nam" << false << "";
        QTest::newRow("glued") << "see@2026-12-13 @2026-12-13." << "see@2026-12-13 @2026-12-13." << false << "";
        QTest::newRow("no such day") << "x @2026-02-30" << "x @2026-02-30" << false << "";
        QTest::newRow("no such time") << "x @2026-12-13 25:00" << "x 25:00" << false << "@2026-12-13";
        QTest::newRow("last date wins") << "a @2026-01-01 b @2026-02-02" << "a @2026-01-01 b" << false << "@2026-02-02";
        QTest::newRow("only tokens") << "! @2026-12-13" << "! @2026-12-13" << false << "";
        QTest::newRow("short hour") << "x @2026-12-13 9:05" << "x" << false << "@2026-12-13 09:05";
    }
    void onlyWholeWordsAreTokens() {
        QFETCH(QString, text); QFETCH(QString, title); QFETCH(bool, important); QFETCH(QString, due);
        const auto parts = pet::todo::tokens(text);
        QCOMPARE(parts.title, title);
        QCOMPARE(parts.important, important);
        QCOMPARE(parts.due.token(), due);
    }
    void shorthandsBecomeDates_data() {
        QTest::addColumn<QString>("entered"); QTest::addColumn<QString>("written");
        const auto row = [](const char *entered, const char *written) { QTest::newRow(entered) << QString(entered) << QString(written); };
        // The clock: Sunday 2026-12-13, 14:30.
        row("@30m", "@2026-12-13 15:00"); row("@2h", "@2026-12-13 16:30"); row("@1h30m", "@2026-12-13 16:00");
        row("@45min", "@2026-12-13 15:15"); row("@1hour", "@2026-12-13 15:30"); row("@2hours", "@2026-12-13 16:30");
        row("@1d", "@2026-12-14"); row("@2d", "@2026-12-15"); row("@1w", "@2026-12-20"); row("@2w", "@2026-12-27");
        row("@today", "@2026-12-13"); row("@Tomorrow", "@2026-12-14"); row("@tmr", "@2026-12-14");
        row("@mon", "@2026-12-14"); row("@fri", "@2026-12-18"); row("@sun", "@2026-12-20");
        row("@15:00", "@2026-12-13 15:00"); row("@9am", "@2026-12-14 09:00"); row("@3pm", "@2026-12-13 15:00");
        row("@12am", "@2026-12-14 00:00"); row("@fri 15:00", "@2026-12-18 15:00"); row("@2d 9:00", "@2026-12-15 09:00");
        row("@tmr 9:30pm", "@2026-12-14 21:30"); row("@nay", "@2026-12-13"); row("@mai", "@2026-12-14");
        row("@t2", "@2026-12-14"); row("@t7", "@2026-12-19"); row("@cn", "@2026-12-20"); row("@5p", "@2026-12-13 14:35");
        row("@2g", "@2026-12-13 16:30"); row("@3ng", "@2026-12-16"); row("@1tuan", "@2026-12-20");
        row("call @mai ! @nam now", "call @2026-12-14 ! @nam now");
        row("fri 3 me@2d @mai. @", "fri 3 me@2d @mai. @");
        row("@fri 3 cats", "@2026-12-18 3 cats"); row("@25:00 @13pm @0m", "@25:00 @13pm @0m");
    }
    void shorthandsBecomeDates() {
        QFETCH(QString, entered); QFETCH(QString, written);
        QCOMPARE(pet::todo::expandShorthands(entered, QDateTime(day, QTime(14, 30, 20))), written);
    }
    void shorthandsCrossMonthsYearsAndClockChanges() {
        const auto expand = [](const QString &text, const QDateTime &now) { return pet::todo::expandShorthands(text, now); };
        QCOMPARE(expand("@1d", QDateTime(QDate(2028, 2, 28), QTime(12, 0))), QString("@2028-02-29"));
        QCOMPARE(expand("@1d", QDateTime(QDate(2026, 12, 31), QTime(12, 0))), QString("@2027-01-01"));
        QCOMPARE(expand("@1h", QDateTime(QDate(2026, 12, 31), QTime(23, 30))), QString("@2027-01-01 00:30"));
        const QTimeZone berlin("Europe/Berlin");
        if (!berlin.isValid()) QSKIP("No time zone data");
        // The clocks jump from 02:00 to 03:00: two real hours later reads 04:30.
        QCOMPARE(expand("@2h", QDateTime(QDate(2026, 3, 29), QTime(1, 30), berlin)), QString("@2026-03-29 04:30"));
        QCOMPARE(expand("@1d", QDateTime(QDate(2026, 3, 28), QTime(2, 30), berlin)), QString("@2026-03-29"));
    }
    void tasksKeepTheirTokens() {
        Document document("## Now\n- [ ] ! first @2026-12-13 15:00\n- [ ] second\n");
        const auto task = document.groups()[1].tasks[0];
        QCOMPARE(task.title, QString("first"));
        QCOMPARE(task.text, QString("! first @2026-12-13 15:00"));
        QVERIFY(task.important);
        QCOMPARE(task.due.token(), QString("@2026-12-13 15:00"));
        // Ticking and moving leave the text as written; adding and editing put the tokens at the end.
        QVERIFY(document.setDone(task.line, true, day));
        QVERIFY(document.bytes().contains("- [x] ! first @2026-12-13 15:00 \xe2\x9c\x93""2026-12-13\n"));
        QCOMPARE(document.groups().last().tasks[0].title, QString("first"));
        QVERIFY(document.add("@2026-12-20 third !"));
        QVERIFY(document.bytes().contains("- [ ] third ! @2026-12-20\n"));
        QVERIFY(!document.rename(lineOf(document, "third"), "third ! @2026-12-20"));
        QVERIFY(document.rename(lineOf(document, "third"), "third"));
        QVERIFY(document.bytes().contains("- [ ] third\n"));
    }
    void onlyPickedOpenTasksAreExpanded() {
        const QDateTime now(day, QTime(14, 30));
        Document document("- [ ] a @mai\r\n  note @mai\r\n- [ ] b @mai\r\n- [x] c @mai\r\ntext @mai\r\n");
        const int a = lineOf(document, "a @mai");
        QVERIFY(document.expand(now, [&](int line) { return line == a; }));
        QCOMPARE(document.bytes(), QByteArray("- [ ] a @2026-12-14\r\n  note @mai\r\n- [ ] b @mai\r\n- [x] c @mai\r\ntext @mai\r\n"));
        QVERIFY(!document.expand(now, [&](int line) { return line == a; }));
    }
    void dueTasksRingWhileWatched() {
        using pet::todo::DueTask;
        using pet::todo::Schedule;
        QTemporaryDir temp;
        const auto at = [](int hour, int minute, int second = 0) { return QDateTime(day, QTime(hour, minute, second)); };
        const QVector<DueTask> tasks{{"inbox", "Call", {day, QTime(15, 0)}}, {"api", "Old", {day.addDays(-1), QTime(9, 0)}},
                                     {"api", "Dated", {day, {}}}};
        const auto titles = [](const QVector<DueTask> &ringing) {
            QStringList found;
            for (const auto &task : ringing) found << task.title;
            return found;
        };
        {
            Schedule schedule(temp.path());
            QCOMPARE(titles(schedule.ringing(tasks, at(14, 59, 30))), QStringList()); // What passed before does not ring.
            QCOMPARE(titles(schedule.ringing(tasks, at(15, 0))), QStringList({"Call"}));
            QCOMPARE(titles(schedule.ringing(tasks, at(15, 0, 30))), QStringList({"Call"})); // Until answered,
            QCOMPARE(titles(schedule.ringing(tasks, at(18, 0))), QStringList({"Call"}));     // even across a lock.
            schedule.snooze(tasks[0].key(), at(18, 15));
            QCOMPARE(titles(schedule.ringing(tasks, at(18, 14, 30))), QStringList());
        }
        {
            Schedule schedule(temp.path()); // A restart keeps the snooze.
            QCOMPARE(titles(schedule.ringing(tasks, at(18, 14, 40))), QStringList());
            QCOMPARE(titles(schedule.ringing(tasks, at(18, 15))), QStringList({"Call"}));
            schedule.answered(tasks[0].key());
            QCOMPARE(titles(schedule.ringing(tasks, at(18, 15, 30))), QStringList());
        }
        Schedule schedule(temp.path());
        schedule.ringing(tasks, at(14, 59, 30));
        QCOMPARE(titles(schedule.ringing(tasks, at(15, 0))), QStringList()); // Given already.
        // Another date starts over, and what is gone is forgotten.
        QVector<DueTask> moved{{"inbox", " call ", {day, QTime(15, 2)}}};
        QCOMPARE(moved[0].key(), tasks[0].key());
        schedule.ringing(moved, at(15, 1, 30));
        QCOMPARE(schedule.ringing(moved, at(15, 2)).size(), 1);
        schedule.ringing({}, at(15, 2, 30));
        QVERIFY(!readFile(temp.path() + "/state.json").contains("call"));
    }
    void whatFellDueWhileAwayDoesNotRing() {
        QTemporaryDir temp;
        pet::todo::Schedule schedule(temp.path());
        const QVector<pet::todo::DueTask> tasks{{"inbox", "Call", {day, QTime(15, 0)}}};
        schedule.ringing(tasks, QDateTime(day, QTime(14, 0)));
        QVERIFY(schedule.ringing(tasks, QDateTime(day, QTime(16, 0))).isEmpty()); // Asleep or locked in between.
    }
    void theMorningCountsTodayAndOverdue() {
        const QDateTime now(day, QTime(9, 0));
        const auto count = pet::todo::morning({{"a", "1", {day, {}}}, {"a", "2", {day, QTime(15, 0)}}, {"a", "3", {day, QTime(8, 0)}},
                                               {"a", "4", {day.addDays(-1), {}}}, {"a", "5", {day.addDays(1), {}}}}, now);
        QCOMPARE(count.today, 2);
        QCOMPARE(count.overdue, 2);
        pet::todo::Schedule schedule(QDir::tempPath() + "/no-state-here");
        QVERIFY(!schedule.morningShown(day));
    }
    void notesAreTheIndentedLines() {
        const QByteArray file = "- [ ] a\r\n    first\r\n\r\n      deeper\r\n- [ ] b\r\n\r\n## Next\r\n";
        Document document(file);
        QCOMPARE(document.groups()[0].tasks[0].note, QString("first\n\n  deeper"));
        QCOMPARE(document.groups()[0].tasks[1].note, QString());
        // The same words change nothing; new ones keep the indent and the line endings.
        QVERIFY(!document.setNote(0, "first\n\n  deeper\n\n"));
        QCOMPARE(document.bytes(), file);
        QVERIFY(document.setNote(lineOf(document, "b"), "\n- [ ] sub\n## not a heading\n"));
        QCOMPARE(document.bytes(), QByteArray("- [ ] a\r\n    first\r\n\r\n      deeper\r\n- [ ] b\r\n  - [ ] sub\r\n"
                                              "  ## not a heading\r\n\r\n## Next\r\n"));
        QCOMPARE(document.openCount(), 2);
        QCOMPARE(document.groups().size(), 2);
        QVERIFY(document.setNote(0, ""));
        QVERIFY(document.bytes().startsWith("- [ ] a\r\n- [ ] b\r\n"));
    }
    void subtasksAreCheckboxLinesUnderATask() {
        const QByteArray file = "## Now\n- [ ] ship\n  Release notes first.\n  - [ ] write tests\n  * [x] build \u2713""2026-12-12\n"
                                "    ```\n    - [ ] not one\n    ```\n- [ ] plain\n\n## Done\n";
        Document document(file);
        const auto &ship = document.groups()[1].tasks[0];
        QCOMPARE(ship.subtasks.size(), 2);
        QCOMPARE(ship.subtasks[0].title, QString("write tests"));
        QVERIFY(!ship.subtasks[0].done);
        QCOMPARE(ship.subtasks[1].title, QString("build"));
        QVERIFY(ship.subtasks[1].done);
        QCOMPARE(ship.subtasks[1].doneOn, QDate(2026, 12, 12));
        QCOMPARE(ship.subtasksDone(), 1);
        QVERIFY(ship.note.contains("Release notes first."));
        QVERIFY(!ship.note.contains("write tests")); // The note keeps what is not a subtask.
        QVERIFY(ship.note.contains("- [ ] not one")); // Not inside a code block.
        QVERIFY(ship.body.contains("write tests"));
        QCOMPARE(document.groups()[1].tasks.size(), 2);
        QCOMPARE(document.openCount(), 2); // Subtasks are not tasks.
        QCOMPARE(document.bytes(), file);

        // Each edit rewrites its own line and no other.
        const int ticking = ship.subtasks[0].line;
        QVERIFY(document.setSubtaskDone(ticking, true, QDate(2026, 12, 15)));
        QVERIFY(document.bytes().contains("  - [x] write tests \u2713""2026-12-15\n"));
        QVERIFY(!document.setSubtaskDone(ticking, true, QDate(2026, 12, 15)));
        QVERIFY(document.setSubtaskDone(ticking, false, QDate()));
        QVERIFY(document.renameSubtask(ticking, " write\nmore tests "));
        QVERIFY(document.bytes().contains("  - [ ] write more tests\n"));
        QVERIFY(document.setSubtaskDone(document.groups()[1].tasks[0].subtasks[1].line, false, QDate()));
        QVERIFY(document.bytes().contains("  * [ ] build\n")); // Its bullet and indent stay, the date goes.
        // A new one goes after the last line of the task, with the indent the others use.
        QVERIFY(document.addSubtask(lineOf(document, "ship"), "ship it"));
        QVERIFY(document.bytes().contains("    ```\n  - [ ] ship it\n- [ ] plain\n"));
        QVERIFY(!document.addSubtask(lineOf(document, "ship"), "  "));
        QVERIFY(document.addSubtask(lineOf(document, "plain"), "first"));
        QVERIFY(document.bytes().contains("- [ ] plain\n  - [ ] first\n\n## Done\n"));
        QVERIFY(document.removeSubtask(document.groups()[1].tasks[1].subtasks[0].line));
        QVERIFY(!document.bytes().contains("[ ] first"));
        // The subtasks travel with their task into Done and back.
        QVERIFY(document.setDone(lineOf(document, "ship"), true, QDate(2026, 12, 15)));
        const auto &done = document.groups()[2].tasks[0];
        QCOMPARE(done.title, QString("ship"));
        QCOMPARE(done.subtasks.size(), 3);
        QVERIFY(document.setDone(done.line, false, {}));
        QCOMPARE(document.groups()[1].tasks.last().subtasks.size(), 3);
        // The note page's words replace every line under the task, subtasks included.
        QVERIFY(document.setNote(lineOf(document, "ship"), "just words"));
        QCOMPARE(document.groups()[1].tasks.last().subtasks.size(), 0);
    }
    void subtasksComeWithATaskToAnotherListAndShowWhenFinished() {
        QTemporaryDir temp;
        Store store(temp.path() + "/todo");
        const auto from = store.create("From"), into = store.create("Into");
        QVERIFY(store.edit(from, [](Document &d) { return d.add("move me", "- [ ] one\n- [x] two \u2713""2026-12-15\nwords"); }));
        QVERIFY(store.edit(from, [](Document &d) { return d.add("done today"); }));
        QVERIFY(store.edit(from, [](Document &d) { return d.setDone(lineOf(d, "done today"), true, QDate(2026, 12, 15)); }));
        QVERIFY(store.moveTask(from, [](const Document &d) { return lineOf(d, "move me"); }, into));
        const auto moved = store.load(into);
        QCOMPARE(moved.groups()[0].tasks.isEmpty() ? moved.groups()[1].tasks[0].subtasks.size() : moved.groups()[0].tasks[0].subtasks.size(), 2);
        // What was finished on a day: top-level tasks by title, subtasks by count; a cleared Done goes on counting.
        auto finished = store.finishedOn(QDate(2026, 12, 15));
        QCOMPARE(finished.titles, QStringList({"done today"}));
        QCOMPARE(finished.subtasks, 1);
        QVERIFY(store.clearDone(from));
        QCOMPARE(store.finishedOn(QDate(2026, 12, 15)).titles, QStringList({"done today"}));
        QVERIFY(store.finishedOn(QDate(2026, 12, 14)).titles.isEmpty());
    }
    void picturesAreFiledByTaskName() {
        QTemporaryDir temp;
        pet::todo::Store store(temp.path() + "/todo");
        const auto first = store.addImage("inbox", "Review PR: the (big) one!", "png1");
        QCOMPARE(first, QString("images/inbox/review-pr-the-big-one-1.png"));
        QCOMPARE(store.addImage("inbox", "Review PR: the (big) one!", "png2"), QString("images/inbox/review-pr-the-big-one-2.png"));
        QCOMPARE(store.addImage("inbox", QString::fromUtf8("Sửa lỗi"), "p"), QString::fromUtf8("images/inbox/sửa-lỗi-1.png"));
        QCOMPARE(store.addImage("inbox", "?!", "p"), QString("images/inbox/image-1.png"));
        QCOMPARE(store.imagePath(first), store.folder() + "/" + first);
        QVERIFY(store.imagePath("images/../projects.json").isEmpty());
        QVERIFY(store.imagePath("/etc/passwd").isEmpty());
        QVERIFY(store.imagePath("//host/share.png").isEmpty());
        QVERIFY(store.imagePath("https://example.com/a.png").isEmpty());
        const auto spaced = pet::todo::imageLink("images/My App/a (1).png");
        QCOMPARE(spaced, QString("![](images/My%20App/a%20%281%29.png)"));
        QCOMPARE(pet::todo::linkedImages(spaced + " ![x](<images/b c.png>) [y](./images/d.png) ![](other.png)"),
                 QStringList({"images/My App/a (1).png", "images/b c.png", "images/d.png"}));
    }
    void deletedTasksTakeTheirPicturesWithThem() {
        QTemporaryDir temp;
        pet::todo::Store store(temp.path() + "/todo");
        const auto own = store.addImage("inbox", "a", "own"), shared = store.addImage("inbox", "a", "shared");
        const auto exists = [&](const QString &image) { return QFileInfo::exists(store.folder() + "/" + image); };
        const auto list = QByteArray("- [ ] a\n  ![](" + own.toUtf8() + ")\n  ![](" + shared.toUtf8() + ")\n- [ ] b\n  ![]("
                                     + shared.toUtf8() + ")\n");
        QVERIFY(store.write("inbox", list));
        pet::todo::Undo undo;
        QVERIFY(store.removeTask("inbox", [](const Document &d) { return d.groups()[0].tasks[0].line; }, &undo));
        QVERIFY(!exists(own));
        QVERIFY(exists(shared)); // Still linked from "b".
        QVERIFY(!QFileInfo::exists(store.folder() + "/archive/" + own));
        QVERIFY(store.undo(undo));
        QVERIFY(exists(own));
        QCOMPARE(readFile(store.path("inbox")), list);
    }
    void archivedTasksKeepTheirPictures() {
        QTemporaryDir temp;
        pet::todo::Store store(temp.path() + "/todo");
        const auto image = store.addImage("inbox", "a", "bytes");
        const auto exists = [&](const QString &file) { return QFileInfo::exists(store.folder() + "/" + file); };
        const QByteArray list = "## Done\n- [x] a\n  ![](" + image.toUtf8() + ")\n";
        QVERIFY(store.write("inbox", list));
        pet::todo::Undo undo;
        QVERIFY(store.clearDone("inbox", &undo));
        QVERIFY(!exists(image));
        QCOMPARE(readFile(store.folder() + "/archive/" + image), QByteArray("bytes")); // Where its link leads from archive/.
        QVERIFY(store.undo(undo));
        QVERIFY(exists(image));
        QVERIFY(!exists("archive/" + image));
        // Its number is not given out again while the archive holds it.
        QVERIFY(store.clearDone("inbox"));
        QCOMPARE(store.addImage("inbox", "a", "new"), QString("images/inbox/a-2.png"));
        // A deleted list's too.
        const auto other = store.create("api");
        const auto picture = store.addImage(other, "x", "p");
        QVERIFY(store.write(other, "- [ ] x\n  ![](" + picture.toUtf8() + ")\n"));
        QVERIFY(store.remove(other, &undo));
        QVERIFY(!exists(picture));
        QVERIFY(exists("archive/" + picture));
        QVERIFY(store.undo(undo));
        QVERIFY(exists(picture));
    }
    void cleaningRemovesOnlyUnlinkedPictures() {
        QTemporaryDir temp;
        pet::todo::Store store(temp.path() + "/todo");
        const auto linked = store.addImage("inbox", "a", "1"), stray = store.addImage("inbox", "b", "2");
        QVERIFY(store.write("inbox", "- [ ] a\n  ![](" + linked.toUtf8() + ")\n"));
        // Spelled by hand another way, a link still keeps its picture.
        const auto other = store.addImage("inbox", "c", "3");
        QVERIFY(store.write("api", "![](IMAGES\\inbox\\C-1.png)\n"));
        pet::todo::Undo undo;
        QCOMPARE(store.cleanImages(&undo), 1);
        QVERIFY(QFileInfo::exists(store.folder() + "/" + other));
        QVERIFY(store.write("api", ""));
        QVERIFY(QFileInfo::exists(store.folder() + "/" + linked));
        QVERIFY(!QFileInfo::exists(store.folder() + "/" + stray));
        QVERIFY(store.undo(undo));
        QCOMPARE(readFile(store.folder() + "/" + stray), QByteArray("2"));
        QCOMPARE(store.cleanImages(), 2);
        QCOMPARE(store.cleanImages(), 0);
    }
    void everyLineSurvivesARoundTrip_data() {
        QTest::addColumn<QByteArray>("file");
        QTest::newRow("empty") << QByteArray();
        QTest::newRow("new list") << QByteArray("## Now\n\n## Next\n");
        QTest::newRow("no final newline") << QByteArray("- [ ] a\n- [x] b");
        QTest::newRow("crlf") << QByteArray("## Now\r\n- [ ] a\r\n  note\r\n");
        QTest::newRow("bom") << QByteArray("\xef\xbb\xbf# Title\n\n- [ ] a\n");
        QTest::newRow("front matter") << QByteArray("---\ntags: [x]\n- [ ] not a task\n---\n\n- [ ] real\n");
        QTest::newRow("mixed") << QByteArray("# Plan\n\nSome text.\n\n* [X] star\n\n```\n- [ ] in code\n```\n- plain item\n"
                                             "  - [ ] nested\n\n\n## Done\n");
        QTest::newRow("not utf-8") << QByteArray("- [ ] a\n\xff\xfe\n");
    }
    void everyLineSurvivesARoundTrip() {
        QFETCH(QByteArray, file);
        QCOMPARE(Document(file).bytes(), file);
    }
    void onlyTaskLinesAreTasks() {
        const Document document("---\n- [ ] front\n---\n```\n- [ ] code\n```\n- [ ] one\n  - [ ] nested\n-[ ] no\n- [] no\n"
                                "* [X] two \xe2\x9c\x93""2026-12-01\n## Later ##\n- [ ] three\n");
        QCOMPARE(titles(document, ""), QStringList({"one", "two"}));
        QCOMPARE(titles(document, "Later"), QStringList({"three"}));
        QCOMPARE(document.openCount(), 2);
        QCOMPARE(document.groups()[0].tasks[0].lines, 2); // The nested line moves with it.
        QCOMPARE(document.groups()[0].tasks[1].doneOn, QDate(2026, 12, 1));
    }
    void addingGoesToTheFirstGroup() {
        Document fresh("## Now\n\n## Next\n");
        QVERIFY(fresh.add("  Review PR \n now "));
        QVERIFY(!fresh.add("   "));
        QCOMPARE(fresh.bytes(), QByteArray("## Now\n- [ ] Review PR   now\n\n## Next\n"));
        Document loose("# Title\n\n- [ ] a\n\n## Now\n- [ ] b\n");
        loose.add("c");
        QCOMPARE(loose.bytes(), QByteArray("# Title\n\n- [ ] a\n- [ ] c\n\n## Now\n- [ ] b\n"));
        Document empty;
        empty.add("first");
        QCOMPARE(empty.bytes(), QByteArray("- [ ] first\n"));
        Document intro("Notes.\n## Done\n");
        intro.add("x");
        QCOMPARE(intro.bytes(), QByteArray("Notes.\n- [ ] x\n\n## Done\n"));
    }
    void tickingMovesToDoneAndBack() {
        const QByteArray before = "# Kept\r\n## Now\r\n- [ ] Fix bug\r\n  with a note\r\n\r\n  and more\r\n- [ ] Other\r\n";
        Document document(before);
        QVERIFY(document.setDone(lineOf(document, "Fix bug"), true, day));
        QCOMPARE(document.bytes(), QByteArray("# Kept\r\n## Now\r\n- [ ] Other\r\n\r\n## Done\r\n"
                                              "- [x] Fix bug \xe2\x9c\x93""2026-12-13\r\n  with a note\r\n\r\n  and more\r\n"));
        QVERIFY(!document.setDone(lineOf(document, "Fix bug"), true, day));
        QVERIFY(document.setDone(lineOf(document, "Fix bug"), false, day));
        QCOMPARE(titles(document, "Now"), QStringList({"Other", "Fix bug"}));
        QCOMPARE(titles(document, "Done"), QStringList());
    }
    void aBoxTickedElsewhereIsUntickedInPlace() {
        Document document("## Now\n- [x] a\n- [ ] b\n");
        QVERIFY(document.setDone(lineOf(document, "a"), false, day));
        QCOMPARE(document.bytes(), QByteArray("## Now\n- [ ] a\n- [ ] b\n"));
    }
    void editsTouchOnlyTheirTask() {
        Document document("intro\n## Now\n* [ ] a\n- [ ] b\n  note\n- [ ] c");
        QVERIFY(document.rename(lineOf(document, "a"), "A!"));
        QVERIFY(!document.rename(lineOf(document, "A!"), " "));
        QVERIFY(document.remove(lineOf(document, "b")));
        QCOMPARE(document.bytes(), QByteArray("intro\n## Now\n* [ ] A!\n- [ ] c"));
    }
    void duesAndImportanceRewriteOnlyTheirLine() {
        using pet::todo::Due;
        const QByteArray before = "## Now\r\n- [ ] call @2026-12-01 the bank ! @2026-12-13 09:00\r\n  a note\r\n- [ ] other\r\n";
        pet::todo::Document document(before);
        QVERIFY(document.setDue(1, Due{QDate(2026, 12, 20), QTime(9, 0)}));
        QCOMPARE(document.bytes(), QByteArray("## Now\r\n- [ ] call @2026-12-01 the bank ! @2026-12-20 09:00\r\n  a note\r\n- [ ] other\r\n"));
        QVERIFY(!document.setDue(1, Due{QDate(2026, 12, 20), QTime(9, 0)})); // No change.
        QVERIFY(document.setImportant(1, false));
        QCOMPARE(document.groups()[1].tasks[0].important, false);
        QVERIFY(!document.setImportant(1, false));
        QVERIFY(document.setImportant(1, true));
        // Taking the date off takes the earlier one too, which would otherwise take its place.
        QVERIFY(document.setDue(1, Due{}));
        QCOMPARE(document.bytes(), QByteArray("## Now\r\n- [ ] call the bank !\r\n  a note\r\n- [ ] other\r\n"));
        QVERIFY(!document.setDue(99, Due{QDate(2026, 12, 20), {}}));
    }
    void aTaskMovesToAnotherList() {
        QTemporaryDir temp;
        pet::todo::Store store(temp.path() + "/todo");
        const QByteArray from = "## Now\n- [ ] stay\n\n## Next\n- [ ] go @2026-12-20 !\n  its note\n  ![](images/inbox/x.png)\n- [x] done\n";
        const QByteArray into = "## Now\n- [ ] here\n\n## Next\n- [ ] there\n";
        QVERIFY(store.write("inbox", from));
        QVERIFY(store.write("other", into));
        const auto at = [](int line) { return [line](const pet::todo::Document &) { return line; }; };
        pet::todo::Undo undo;
        QVERIFY(store.moveTask("inbox", at(4), "other", &undo));
        QCOMPARE(readFile(store.path("inbox")), QByteArray("## Now\n- [ ] stay\n\n## Next\n- [x] done\n"));
        QCOMPARE(readFile(store.path("other")),
                 QByteArray("## Now\n- [ ] here\n\n## Next\n- [ ] there\n- [ ] go ! @2026-12-20\n  its note\n  ![](images/inbox/x.png)\n"));
        QVERIFY(store.undo(undo));
        QCOMPARE(readFile(store.path("inbox")), from);
        QCOMPARE(readFile(store.path("other")), into);
        // A list without that group takes it where a new task goes, and one with no file is made and unmade.
        QVERIFY(store.moveTask("inbox", at(4), "bare", &undo));
        QVERIFY(readFile(store.path("bare")).contains("- [ ] go ! @2026-12-20\n  its note\n"));
        QVERIFY(store.undo(undo));
        QVERIFY(!QFileInfo::exists(store.path("bare")));
        QVERIFY(!store.moveTask("inbox", at(7), "other")); // Done tasks stay.
        QVERIFY(!store.moveTask("inbox", at(1), "inbox"));
    }
    void movingWithinAndBetweenGroups() {
        const QByteArray start = "## Now\n- [ ] a\n- [ ] b\n  note\n- [ ] c\n\n## Next\n";
        Document document(start);
        QVERIFY(document.move(lineOf(document, "c"), 1, 0, day));
        QCOMPARE(titles(document, "Now"), QStringList({"c", "a", "b"}));
        QVERIFY(document.move(lineOf(document, "c"), 1, -1, day));
        QCOMPARE(document.bytes(), start);
        QVERIFY(!document.move(lineOf(document, "a"), 1, 0, day)); // Onto itself.
        QVERIFY(!document.move(lineOf(document, "a"), 1, 1, day));
        QVERIFY(document.move(lineOf(document, "b"), 2, -1, day));
        QCOMPARE(document.bytes(), QByteArray("## Now\n- [ ] a\n- [ ] c\n\n## Next\n- [ ] b\n  note\n"));
    }
    void movingIntoDoneTicks() {
        Document document("## Now\n- [ ] a\n## Done\n- [x] z\n");
        QVERIFY(document.move(lineOf(document, "a"), 2, 0, day));
        QCOMPARE(document.bytes(), QByteArray("## Now\n## Done\n- [x] a \xe2\x9c\x93""2026-12-13\n- [x] z\n"));
        QVERIFY(document.move(lineOf(document, "a"), 1, -1, day));
        QCOMPARE(document.bytes(), QByteArray("## Now\n- [ ] a\n## Done\n- [x] z\n"));
    }
    void clearingDoneTakesTheSection() {
        Document document("## Now\n- [ ] a\n\n## Done\n- [x] b\n  note\n");
        QCOMPARE(document.takeDone(), QByteArray("## Done\n- [x] b\n  note\n"));
        QCOMPARE(document.bytes(), QByteArray("## Now\n- [ ] a\n"));
        QCOMPARE(document.takeDone(), QByteArray());
    }
    void mergingKeepsGroups() {
        Document into("## Now\n- [ ] a\n\n## Done\n- [x] d\n");
        into.merge(Document("## Now\n- [ ] b\n## Someday\n- [ ] c\n## Done\n- [x] e\n"));
        QCOMPARE(titles(into, "Now"), QStringList({"a", "b"}));
        QCOMPARE(titles(into, "Someday"), QStringList({"c"}));
        QCOMPARE(titles(into, "Done"), QStringList({"d", "e"}));
        QCOMPARE(into.groups().last().name, QString("Done"));
    }
    void remotesNormalize_data() {
        QTest::addColumn<QString>("url"); QTest::addColumn<QString>("expected");
        QTest::newRow("scp") << "git@github.com:you/x.git" << "github.com/you/x";
        QTest::newRow("https") << "https://GitHub.com/you/x" << "github.com/you/x";
        QTest::newRow("ssh port") << "ssh://git@host.example:2222/a/b.git/" << "host.example/a/b";
        QTest::newRow("token") << "https://user:secret@github.com/you/x.git" << "github.com/you/x";
        QTest::newRow("local path") << "/srv/git/x.git" << "";
        QTest::newRow("file url") << "file:///srv/git/x.git" << "";
        QTest::newRow("windows path") << "C:\\git\\x" << "";
        QTest::newRow("relative") << "../x" << "";
    }
    void remotesNormalize() {
        QFETCH(QString, url); QFETCH(QString, expected);
        QCOMPARE(pet::todo::normalizeRemote(url), expected);
    }
    void repositoriesAndWorktreesAreRead() {
        QTemporaryDir temp;
        const auto root = QFileInfo(temp.path()).canonicalFilePath();
        repository(root + "/main", "git@github.com:you/x.git");
        QDir().mkpath(root + "/main/src/deep");
        const auto inside = pet::todo::inspect(root + "/main/src/deep");
        QCOMPARE(inside.root, root + "/main");
        QCOMPARE(inside.main, root + "/main");
        QCOMPARE(inside.remote, QString("github.com/you/x"));
        writeFile(root + "/main/.git/worktrees/fix/commondir", "../..\n");
        writeFile(root + "/fix/.git", ("gitdir: " + root + "/main/.git/worktrees/fix\n").toUtf8());
        const auto worktree = pet::todo::inspect(root + "/fix");
        QCOMPARE(worktree.root, root + "/fix");
        QCOMPARE(worktree.main, root + "/main");
        QCOMPARE(worktree.remote, QString("github.com/you/x"));
        QDir().mkpath(root + "/plain");
        const auto plain = pet::todo::inspect(root + "/plain");
        QVERIFY(plain.remote.isEmpty());
        QCOMPARE(plain.home(), root + "/plain");
        QVERIFY(pet::todo::inspect("relative/path").folder.isEmpty());
        QVERIFY(pet::todo::inspect("").folder.isEmpty());
    }
    void matchingOrder() {
        QTemporaryDir temp;
        const auto root = QFileInfo(temp.path()).canonicalFilePath();
        repository(root + "/mono", "https://github.com/you/mono");
        QDir().mkpath(root + "/mono/packages/api/src");
        repository(root + "/local", "");
        QDir().mkpath(root + "/local/sub");
        pet::todo::Index index;
        index.lists = {{"by-remote", "r", "github.com/you/mono", {}},
                       {"package", "p", {}, {root + "/mono/packages/api"}},
                       {"parent", "q", {}, {root + "/mono/packages"}},
                       {"local", "l", {}, {root + "/local"}}};
        const auto match = [&](const QString &folder) { return pet::todo::match(index, pet::todo::inspect(folder)); };
        QCOMPARE(match(root + "/mono/packages/api/src"), QString("package")); // The deepest linked folder.
        QCOMPARE(match(root + "/mono/packages"), QString("parent"));
        QCOMPARE(match(root + "/mono"), QString("by-remote"));
        QCOMPARE(match(root + "/local/sub"), QString("local"));
        QCOMPARE(match(root), QString());
        // The home folder matches only itself, so a stray link to it does not claim every project.
        index.lists = {{"home", "h", {}, {QDir::homePath()}}};
        QCOMPARE(match(QDir::homePath() + "/no-such-project"), QString());
        QCOMPARE(match(QDir::homePath()), QString("home"));
    }
    void storeMakesAndListsLists() {
        QTemporaryDir temp;
        const auto root = QFileInfo(temp.path()).canonicalFilePath();
        Store store(root + "/todo");
        repository(root + "/work/api", "https://github.com/work/api");
        repository(root + "/oss/api", "https://github.com/oss/api");
        const auto first = store.create("api", pet::todo::inspect(root + "/work/api"));
        const auto second = store.create("api", pet::todo::inspect(root + "/oss/api"));
        QCOMPARE(first, QString("api"));
        QCOMPARE(second, QString("api-2"));
        QCOMPARE(store.match(root + "/work/api"), first);
        QCOMPARE(store.match(root + "/oss/api"), second);
        QCOMPARE(store.create("inbox"), QString("inbox-2"));
        QCOMPARE(store.create("../up/con"), QString("-up-con"));
        QVERIFY(!Store::validSlug("con"));
        QVERIFY(!Store::validSlug("../x"));
        QCOMPARE(store.create("  "), QString());
        QCOMPARE(readFile(store.path(first)), QByteArray("## Now\n\n## Next\n"));
        writeFile(store.path("by-hand"), "- [ ] a\n");
        QCOMPARE(store.find("BY-HAND"), QString("by-hand"));
        QVERIFY(store.rename("by-hand", "My list"));
        QCOMPARE(store.name("by-hand"), QString("My list"));
        QCOMPARE(store.find("my list"), QString("by-hand"));
        // A folder has one answer: linking it elsewhere takes it away.
        QVERIFY(store.link("by-hand", root + "/work/api"));
        QCOMPARE(store.match(root + "/work/api"), QString("by-hand"));
        QVERIFY(store.ignore(root + "/plain"));
        QVERIFY(pet::todo::ignored(store.index(), pet::todo::inspect(root + "/plain")));
    }
    void aNewerProjectsFileIsLeftAlone() {
        QTemporaryDir temp;
        Store store(temp.path());
        const QByteArray newer = "{\"schema_version\": 2, \"lists\": []}";
        writeFile(store.indexPath(), newer);
        QCOMPARE(store.create("a"), QString());
        QVERIFY(!store.error().isEmpty());
        QCOMPARE(readFile(store.indexPath()), newer);
    }
    void changesAreUndoneOnlyWhileNothingElseChanged() {
        QTemporaryDir temp;
        Store store(temp.path());
        pet::todo::Undo undo;
        QVERIFY(store.edit(Store::inbox, [](Document &d) { return d.add("a"); }, &undo));
        QVERIFY(store.undo(undo));
        QVERIFY(!QFile::exists(store.path(Store::inbox)));
        QVERIFY(store.edit(Store::inbox, [](Document &d) { return d.add("a"); }, &undo));
        writeFile(store.path(Store::inbox), "- [ ] theirs\n");
        QVERIFY(!store.undo(undo));
        QCOMPARE(readFile(store.path(Store::inbox)), QByteArray("- [ ] theirs\n"));
        const QByteArray stale = "- [ ] mine\n";
        QVERIFY(!store.write(Store::inbox, "- [ ] overwritten\n", &stale));
        QVERIFY(store.error().isEmpty());
        QCOMPARE(readFile(store.path(Store::inbox)), QByteArray("- [ ] theirs\n"));
    }
    void clearedAndRemovedTasksGoToTheArchive() {
        QTemporaryDir temp;
        Store store(temp.path());
        const auto slug = store.create("p");
        writeFile(store.path(slug), "## Now\n- [ ] a\n## Done\n- [x] b\n");
        pet::todo::Undo undo;
        QVERIFY(store.clearDone(slug, &undo));
        QCOMPARE(readFile(temp.path() + "/archive/p.md"), QByteArray("## Done\n- [x] b\n"));
        QVERIFY(store.undo(undo));
        QVERIFY(!QFile::exists(temp.path() + "/archive/p.md"));
        const auto before = readFile(store.path(slug));
        QVERIFY(store.remove(slug, &undo));
        QVERIFY(store.index().lists.isEmpty());
        QCOMPARE(readFile(temp.path() + "/archive/p.md"), before);
        QVERIFY(store.undo(undo));
        QCOMPARE(readFile(store.path(slug)), before);
        QCOMPARE(store.index().lists.size(), 1);
    }
    void mergingMovesTasksAndFolders() {
        QTemporaryDir temp;
        const auto root = QFileInfo(temp.path()).canonicalFilePath();
        repository(root + "/a", "https://github.com/you/a");
        Store store(root + "/todo");
        const auto from = store.create("from", pet::todo::inspect(root + "/a"));
        const auto into = store.create("into");
        QVERIFY(store.edit(from, [](Document &d) { return d.add("moved"); }));
        QVERIFY(store.merge(from, into));
        QVERIFY(!QFile::exists(store.path(from)));
        QCOMPARE(titles(store.load(into), "Now"), QStringList({"moved"}));
        QCOMPARE(store.match(root + "/a"), into);
        QCOMPARE(store.index().lists.size(), 1);
    }
    void thousandsOfTasksLoadQuickly() {
        QByteArray data = "## Now\n";
        for (int i = 0; i < 5000; ++i) data += "- [ ] task " + QByteArray::number(i) + "\n  with a note\n";
        QElapsedTimer timer; timer.start();
        const Document document(data);
        const auto elapsed = timer.elapsed();
        QCOMPARE(document.openCount(), 5000);
        qInfo("5000 tasks parsed in %lld ms", static_cast<long long>(elapsed));
        QVERIFY(elapsed < 2000);
    }
#if defined(PET_TEST_NATIVE) && defined(Q_OS_LINUX)
    void theCommandWritesTheFilesAndTellsThePet() {
        QTemporaryDir temp;
        const auto root = QFileInfo(temp.path()).canonicalFilePath();
        // Its own data and runtime folders: neither the user's lists nor a running pet are touched.
        qputenv("XDG_DATA_HOME", (root + "/data").toUtf8());
        qputenv("XDG_RUNTIME_DIR", root.toUtf8());
        QDir().mkpath(root + "/project");
        pet::Receiver receiver;
        QStringList commands;
        receiver.todo = [&](const QString &command) { commands << command; };
        QString error;
        QVERIFY2(receiver.start(error), qPrintable(error));
        QString output;
        const auto run = [&](QStringList arguments) {
            QProcess process;
            process.setWorkingDirectory(root + "/project");
            process.start(APP_PATH, QStringList{"todo"} + arguments);
            if (!process.waitForFinished(10000)) return -1;
            output = QString::fromUtf8(process.readAllStandardOutput() + process.readAllStandardError());
            return process.exitCode();
        };
        const auto folder = root + "/data/agent-pet/todo";
        QCOMPARE(run({"add", "Write", "the notes"}), 0);
        QCOMPARE(readFile(folder + "/inbox.md"), QByteArray("## Now\n- [ ] Write the notes\n\n## Next\n"));
        QTRY_COMPARE(commands, QStringList({"reload"}));
        Store store(folder);
        const auto list = store.create("Project", pet::todo::inspect(root + "/project"));
        QCOMPARE(run({"add", "Review PR"}), 0); // Matched from the current folder.
        QCOMPARE(run({"add", "Review docs"}), 0);
        QCOMPARE(titles(store.load(list), "Now"), QStringList({"Review PR", "Review docs"}));
        QCOMPARE(run({"list"}), 0);
        QVERIFY2(output.contains("2. Review docs"), qPrintable(output));
        QCOMPARE(run({"add", "--sub", "outline", "--sub", "draft", "Write the guide"}), 0);
        QVERIFY2(output.contains("[ ] outline") && output.contains("[ ] draft"), qPrintable(output));
        QCOMPARE(run({"list"}), 0);
        QVERIFY2(output.contains("Write the guide\n    [ ] outline\n    [ ] draft\n"), qPrintable(output));
        QCOMPARE(run({"list", "--json"}), 0);
        QVERIFY2(output.contains("\"subtasks\":[{\"done\":false,\"title\":\"outline\"}"), qPrintable(output));
        QCOMPARE(run({"done", "Write the guide"}), 0);
        QCOMPARE(run({"done", "review"}), 1); // Two tasks match.
        QCOMPARE(run({"done", "2"}), 0);
        QCOMPARE(run({"done", "Review PR"}), 0);
        QCOMPARE(store.load(list).openCount(), 0);
        QCOMPARE(run({"done", "nothing"}), 1);
        QCOMPARE(run({"add", "--list", "inbox", "--", "--flags"}), 0);
        QCOMPARE(run({"list", "--all", "--json"}), 0);
        QVERIFY2(output.contains("\"--flags\""), qPrintable(output));
        QCOMPARE(run({"add", "Ship", "!", "@2030-01-02", "9:00"}), 0);
        QVERIFY(readFile(store.path(list)).contains("- [ ] Ship ! @2030-01-02 09:00"));
        QCOMPARE(run({"add", "Later @2d"}), 0);
        QVERIFY(readFile(store.path(list)).contains("- [ ] Later @" + QDate::currentDate().addDays(2).toString(Qt::ISODate).toUtf8()));
        QCOMPARE(run({"list", "--json"}), 0);
        QVERIFY2(output.contains("\"due\":\"2030-01-02 09:00\""), qPrintable(output));
        QVERIFY2(output.contains("\"important\":true"), qPrintable(output));
        QCOMPARE(run({"done", "Ship"}), 0);
        QCOMPARE(run({"add", "--list", "nope", "x"}), 1);
        QCOMPARE(run({"add"}), 1);
        QCOMPARE(run({"open"}), 0);
        QTRY_VERIFY(commands.contains("open"));
        QCOMPARE(commands.count("open"), 1);
        QCOMPARE(run({"open", "--list", "Project"}), 0);
        QTRY_VERIFY(commands.contains("open:" + list));
        QCOMPARE(run({"open", "--list", "nope"}), 1);
    }
#endif
};
QTEST_GUILESS_MAIN(TodoTests)
#include "todo_tests.moc"
