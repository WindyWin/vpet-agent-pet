#pragma once
#include "todo/store.h"
#include "todo_switcher.h"
#include <QDate>
#include <QPlainTextEdit>
#include <QSet>
#include <QTimer>
#include <QTreeWidget>
#include <QWidget>
#include <functional>
#include <optional>

class QHBoxLayout;
class QLabel;
class QLineEdit;
class QPushButton;
class QStackedWidget;
class QToolButton;
class QVBoxLayout;

namespace pet {
class NoteEdit;
class NotePage;
class TodoComposer;
// A group's tasks as they are shown, each with its place among the tasks of the same title and state.
QVector<std::pair<todo::Task, int>> ordered(const todo::Group &group, const QDateTime &time);
// Unfinished and late, due today or important: what "Needs attention" keeps.
bool urgent(const todo::Task &task, const QDateTime &time);
// The checklist: group rows and task rows. It only reports what the user asked for; the panel changes the files.
class TodoTree : public QTreeWidget {
    Q_OBJECT
public:
    enum Role { SlugRole = Qt::UserRole, GroupRole, TitleRole, DoneRole, NthRole, HeaderRole, CountRole,
                TextRole, ImportantRole, DueRole, UrgencyRole, NoteRole,
                PreviewRole, PicturesRole, KindRole, ProgressRole, SubRole, SubDoneRole };
    // What a row is. Heading is a list's `##` group; the rest but Task and Subtask are of the overview. A Subtask is
    // a child of its Task's row; its SlugRole, GroupRole, TitleRole, DoneRole and NthRole name that task, SubRole
    // says which subtask it is (-2 for one not written yet), TextRole has its words and SubDoneRole its box.
    enum Kind { Task, Heading, Project, Label, Fold, EmptyList, Hint, Subtask };
    // How soon a task's date is: what colours its label.
    enum Urgency { Later, Today, Overdue };
    explicit TodoTree(QWidget *parent = nullptr);
    bool editing() const { return state() == EditingState; }
    void edit(QTreeWidgetItem *item);
    void cancelEdit(); // Closes the editor, keeping nothing.
signals:
    void openRequested(const QString &slug); // A project's ›, or Ctrl+Enter on it.
    void addRequested(const QString &slug);  // A project's +.
    void toggled(QTreeWidgetItem *item);
    void removeRequested(QTreeWidgetItem *item);
    void renamed(QTreeWidgetItem *item, const QString &title);
    // Dropped into `target`'s group, before `target` when it is a task, else at the end.
    void moved(QTreeWidgetItem *item, QTreeWidgetItem *target, bool below);
    void typed(const QString &text); // Typing goes to the add box.
    void editingDone();
    void noteRequested(QTreeWidgetItem *item);
    void menuRequested(QTreeWidgetItem *item, const QPoint &where); // ⋯, the right button, the Menu key.
    // Pasted onto the current task, or dropped onto one.
    void pictured(QTreeWidgetItem *item, const QVector<QImage> &pictures);
protected:
    void keyPressEvent(QKeyEvent *) override;
    void mouseReleaseEvent(QMouseEvent *) override;
    void contextMenuEvent(QContextMenuEvent *) override;
    // The delegate draws the fold arrows; the style would paint its selection colour beside the rows.
    void drawBranches(QPainter *, const QRect &, const QModelIndex &) const override {}
    void dragEnterEvent(QDragEnterEvent *) override;
    void dragMoveEvent(QDragMoveEvent *) override;
    void dropEvent(QDropEvent *) override;
    void resizeEvent(QResizeEvent *) override;
    void closeEditor(QWidget *editor, QAbstractItemDelegate::EndEditHint hint) override;
};

// The todo panel beside the pet (docs/adr/0066-todo-lists.md, 0068-todo-overview.md): an overview of every list, a
// page for each with its checklist and Markdown, and the question about a new project's folder. It closes on an
// outside click unless pinned. The files are the only copy: every action reads them again, and nothing typed is
// written over a change made elsewhere.
class TodoPanel : public QWidget {
    Q_OBJECT
public:
    // Open tasks, in every list together, from which the pet remarks on the load.
    static constexpr int busyAt = 15, swampedAt = 30;
    static int loadLevel(int open) { return open >= swampedAt ? 2 : open >= busyAt ? 1 : 0; }
    explicit TodoPanel(todo::Store &store, QWidget *parent = nullptr);
    // False when unsaved text that conflicts with the file keeps the current list open.
    bool showList(const QString &slug);
    // Likewise. `top` forgets where the overview was left.
    bool showOverview(bool top = false);
    QString list() const { return overview_ ? QString() : list_; } // Empty on the overview.
    // The list of the latest session's folder; `ask` is that folder while it has none and may be asked about.
    void setSession(const QString &list, const todo::Repo &ask);
    void reveal(const QString &slug, const QString &title); // Selects a task on the overview.
    void resume(); // Reopened soon after closing: back to the page it was on.
    bool asking() const; // The question about a folder is up.
    void reload(); // The files may have changed.
    void leaveNote(); // Back from a task's note to the checklist, saving it.
    // Saves typed Markdown; false when the file changed underneath. While typing (`all` false), the line with the
    // cursor keeps its shorthand as written.
    bool flush(bool all = true);
    void stashUnsaved(); // Before quitting: keeps text that could not be saved in the archive.
    void present(); // Shows and takes the keyboard.
    bool pinned() const;
    void setPinned(bool pinned);
    bool undo();
    void place(const QRect &pet, const QVector<QRect> &screens);
    std::function<QDateTime()> now; // Replaceable for tests.
    std::function<void(const QString &path)> openFile; // Likewise.
signals:
    void changed();               // The panel wrote the files.
    void ticked(int left);        // A task was finished; `left` are still open in its list.
    void unticked();              // A finished task is open again.
    void added();                 // The user added a task.
    void notNow(const QString &folder);
    void linked();                // A folder got a list, or was told to get none.
    void resized();               // It needs placing again.
    void visibilityChanged(bool visible);
protected:
    void changeEvent(QEvent *) override;
    void closeEvent(QCloseEvent *) override;
    void showEvent(QShowEvent *) override;
    void hideEvent(QHideEvent *) override;
    void keyPressEvent(QKeyEvent *) override;
    void paintEvent(QPaintEvent *) override;
private:
    // An outside click closes it; a moment with no active window gets a second look (outsideGraceMs).
    void closeIfOutside(bool lookAgain);
    static constexpr int outsideGraceMs = 150;
    enum Page { Lists, Folders, Naming, Note };
    enum class Name { New, Rename };
    // Where the user was in a tree: the selected task or project and the scroll position.
    struct Mark {
        int kind = -1, row = -1, scroll = 0;
        QString slug, group, title;
        bool done = false;
        int nth = 0, sub = -1;
    };
    using Documents = QVector<std::pair<QString, todo::Document>>;
    void retranslate();
    void setPage(Page page);
    void fit(); // Larger while reading a note with pictures, and never taller than the screen.
    void refresh();     // Rebuilds what is shown from the files.
    void rebuild();     // The checklist.
    void buildList(const Documents &documents, const QDateTime &time);
    void buildOverview(const Documents &documents, const QDateTime &time);
    void fillTask(QTreeWidgetItem *item, const QString &slug, const QString &group, const todo::Task &task, int nth,
                  const QDateTime &time) const;
    // The subtasks of an open task, as child rows.
    void fillSubtasks(QTreeWidgetItem *item, const QString &slug, const QString &group, const todo::Task &task, int nth) const;
    QTreeWidgetItem *rowOf(const QString &slug, const QString &group, const QString &title, int nth, bool done) const; // Or null.
    void startSubtask(QTreeWidgetItem *task);            // A new subtask row, open for typing.
    void toggleSubtask(QTreeWidgetItem *item);
    void renameSubtask(QTreeWidgetItem *item, const QString &text);
    void removeSubtask(QTreeWidgetItem *item);
    Mark mark() const;
    QVector<QTreeWidgetItem *> openRows() const; // Unfinished tasks, top to bottom.
    void makeOverviewParts(QVBoxLayout *layout);
    void retranslateOverview();
    void updateStrip();
    void updateFilter(const Documents &documents, const QDateTime &time);
    void updateNudge(int open);
    void updateTarget();
    void openSwitcher(TodoSwitcher::Mode mode);
    QVector<TodoSwitcher::Entry> entries() const;
    QVector<todo::ListInfo> sortedLists() const; // By name, as the interface's language orders them.
    QString nameOf(const QString &slug) const;
    void create(const QString &name); // From the switcher; empty asks for one.
    void createForFolder();
    void joinFolder();
    void loadMarkdown();
    void showFolders();
    void askName(Name purpose);
    void acceptName();
    void updateHeader();
    void setMarkdown(bool markdown);
    void add();
    void toggle(QTreeWidgetItem *item);
    void removeTask(QTreeWidgetItem *item);
    void renameTask(QTreeWidgetItem *item, const QString &text);
    void expandTyped(bool all); // Shorthands of the Markdown lines the user changed.
    void moveTask(QTreeWidgetItem *item, QTreeWidgetItem *target, bool below);
    void actionMenu();
    void taskMenu(QTreeWidgetItem *item, const QPoint &where);
    void remember(const todo::Undo &undo, const QString &message, bool tick = false);
    void forgetUndo();
    void setStatus(const QString &text, const QString &action = {}, const QString &other = {});
    void report(const QString &what); // A write that failed.
    void conflict();
    QString shownName() const;
    void openNote(QTreeWidgetItem *item);
    bool saveNote();   // False when the file changed underneath; the words stay on screen.
    void reloadNote(); // After a change from outside.
    // Files the pictures for a task and returns their links; added to `undo` when given.
    QStringList file(const QString &slug, const QString &title, const QVector<QImage> &pictures, todo::Undo *undo = nullptr);
    void attach(QTreeWidgetItem *item, const QVector<QImage> &pictures); // To the end of the task's note.
    void pictureMarkdown(const QVector<QImage> &pictures);               // Into the Markdown view.
    void cleanImages();

    todo::Store &store_;
    bool overview_ = true;
    QString list_ = todo::Store::inbox; // The list page's, also while the overview is up.
    QString session_;                   // The latest session's list, or empty.
    QString target_ = todo::Store::inbox; // Where the overview adds.
    Mark overviewAt_;                   // Where the overview was left.
    std::optional<Mark> next_;          // What the next build restores, when it is of another view.
    QByteArray shown_;      // What the views were built from.
    QByteArray loaded_;     // The file as the Markdown view last read or wrote it.
    QByteArray typedSince_; // The file before what the user typed there since: its lines keep their shorthands.
    bool markdown_ = false, dirty_ = false, conflicted_ = false, loading_ = false, stale_ = false, modal_ = false;
    bool unexpanded_ = false; // Saved while typing, so the cursor's line may still hold a shorthand.
    bool crlf_ = false, bom_ = false;
    todo::Repo asked_;      // The folder the question is about.
    Name naming_ = Name::New;
    QSet<QString> collapsed_, expandedDone_;
    // Another subtask is typed under this task (list, group, title, place among the same, and state) once the
    // one before is saved.
    struct More { QString slug, group, title; int nth = 0; bool done = false; };
    std::optional<More> moreSubtasks_;
    QVector<std::pair<todo::Undo, bool>> undos_; // Whether each was a tick.
    bool urgent_ = false;   // The overview shows only what needs attention.
    QTimer saveTimer_, statusTimer_;
    QSize bound_;           // What the pet's screen leaves for the panel.

    QToolButton *back_, *picker_, *pin_, *menu_, *later_, *askMore_, *nudgeClose_;
    QStackedWidget *pages_, *views_;
    QPushButton *checklistTab_, *markdownTab_;
    TodoTree *tree_;
    TodoComposer *composer_;
    TodoSwitcher *switcher_;
    QLineEdit *name_;
    NoteEdit *editor_;
    NotePage *note_;
    QString noteSlug_, noteGroup_, noteTitle_, noteLoaded_; // The task whose note is open, and the note as read.
    bool noteDone_ = false, noteDirty_ = false, noteConflicted_ = false;
    int noteNth_ = 0;
    QPushButton *sessionButton_, *create_, *join_, *allTasks_, *urgentTasks_;
    QWidget *filter_;
    QWidget *ask_, *nudgeRow_;
    QAction *never_;
    QLabel *askText_, *nudge_, *doneMark_, *banner_;
    QLabel *foldersTitle_, *nameLabel_, *status_;
    QPushButton *linkFolder_, *foldersBack_, *nameOk_, *nameCancel_;
    QPushButton *action_, *otherAction_;
    QVBoxLayout *folderRows_;
};
}
