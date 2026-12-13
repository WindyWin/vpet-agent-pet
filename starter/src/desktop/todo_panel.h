#pragma once
#include "todo/store.h"
#include <QDate>
#include <QPlainTextEdit>
#include <QSet>
#include <QTimer>
#include <QTreeWidget>
#include <QWidget>
#include <functional>

class QHBoxLayout;
class QLabel;
class QLineEdit;
class QPushButton;
class QStackedWidget;
class QToolButton;
class QVBoxLayout;

namespace pet {
// The checklist: group rows and task rows. It only reports what the user asked for; the panel changes the files.
class TodoTree : public QTreeWidget {
    Q_OBJECT
public:
    enum Role { SlugRole = Qt::UserRole, GroupRole, TitleRole, DoneRole, NthRole, HeaderRole, CountRole,
                TextRole, ImportantRole, DueRole, UrgencyRole };
    // How soon a task's date is: what colours its label.
    enum Urgency { Later, Today, Overdue };
    explicit TodoTree(QWidget *parent = nullptr);
    bool editing() const { return state() == EditingState; }
    void edit(QTreeWidgetItem *item);
signals:
    void toggled(QTreeWidgetItem *item);
    void removeRequested(QTreeWidgetItem *item);
    void renamed(QTreeWidgetItem *item, const QString &title);
    // Dropped into `target`'s group, before `target` when it is a task, else at the end.
    void moved(QTreeWidgetItem *item, QTreeWidgetItem *target, bool below);
    void typed(const QString &text); // Typing goes to the add box.
    void editingDone();
protected:
    void keyPressEvent(QKeyEvent *) override;
    // The delegate draws the fold arrows; the style would paint its selection colour beside the rows.
    void drawBranches(QPainter *, const QRect &, const QModelIndex &) const override {}
    void dropEvent(QDropEvent *) override;
    void resizeEvent(QResizeEvent *) override;
    void closeEditor(QWidget *editor, QAbstractItemDelegate::EndEditHint hint) override;
};

// The todo panel beside the pet (docs/adr/0066-todo-lists.md): a list picker, a checklist and the file's Markdown,
// and the questions about a new project's folder. It closes on an outside click unless pinned. The files are the
// only copy: every action reads them again, and nothing typed is written over a change made elsewhere.
class TodoPanel : public QWidget {
    Q_OBJECT
public:
    static const QString allLists; // Every list, grouped by list; no Markdown view.
    explicit TodoPanel(todo::Store &store, QWidget *parent = nullptr);
    // False when unsaved text that conflicts with the file keeps the current list open.
    bool showList(const QString &slug);
    QString list() const { return list_; }
    void askAbout(const todo::Repo &repo); // "Session started in …": make a list or join one.
    bool asking() const;
    void reload(); // The files may have changed.
    // Saves typed Markdown; false when the file changed underneath. While typing (`all` false), the line with the
    // cursor keeps its shorthand as written.
    bool flush(bool all = true);
    void stashUnsaved(); // Before quitting: keeps text that could not be saved in the archive.
    void present(); // Shows and takes the keyboard.
    bool pinned() const;
    void setPinned(bool pinned);
    int openCount() const; // Of the list shown.
    bool undo();
    void place(const QRect &pet, const QVector<QRect> &screens);
    std::function<QDateTime()> now; // Replaceable for tests.
signals:
    void listChanged(const QString &slug);
    void changed();               // The panel wrote the files.
    void ticked(int left);        // A task was finished; `left` are still open in its list.
    void notNow(const QString &folder);
    void linked();                // A folder got a list, or was told to get none.
    void visibilityChanged(bool visible);
protected:
    void changeEvent(QEvent *) override;
    void closeEvent(QCloseEvent *) override;
    void showEvent(QShowEvent *) override;
    void hideEvent(QHideEvent *) override;
    void keyPressEvent(QKeyEvent *) override;
    void paintEvent(QPaintEvent *) override;
private:
    enum Page { Lists, Prompt, Folders, Naming };
    enum class Name { New, Rename };
    void retranslate();
    void setPage(Page page);
    void refresh();     // Rebuilds what is shown from the files.
    void rebuild();     // The checklist.
    QVector<QTreeWidgetItem *> openRows() const; // Unfinished tasks, top to bottom.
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
    void listMenu();
    void actionMenu();
    void remember(const todo::Undo &undo, const QString &message);
    void forgetUndo();
    void setStatus(const QString &text, const QString &action = {}, const QString &other = {});
    void report(const QString &what); // A write that failed.
    void conflict();
    QString shownName() const;

    todo::Store &store_;
    QString list_ = todo::Store::inbox;
    QByteArray shown_;      // What the views were built from.
    QByteArray loaded_;     // The file as the Markdown view last read or wrote it.
    QByteArray typedSince_; // The file before what the user typed there since: its lines keep their shorthands.
    bool markdown_ = false, dirty_ = false, conflicted_ = false, loading_ = false, stale_ = false, modal_ = false;
    bool unexpanded_ = false; // Saved while typing, so the cursor's line may still hold a shorthand.
    bool crlf_ = false, bom_ = false;
    todo::Repo asked_;      // The folder the prompt asks about.
    Name naming_ = Name::New;
    Page back_ = Lists;
    QSet<QString> collapsed_, expandedDone_;
    QVector<todo::Undo> undos_;
    QTimer saveTimer_, statusTimer_;

    QToolButton *picker_, *pin_, *menu_;
    QStackedWidget *pages_, *views_;
    QPushButton *checklistTab_, *markdownTab_;
    TodoTree *tree_;
    QLineEdit *add_, *name_;
    QPlainTextEdit *editor_;
    QLabel *promptText_, *foldersTitle_, *nameLabel_, *status_;
    QPushButton *create_, *join_, *later_, *never_, *linkFolder_, *foldersBack_, *nameOk_, *nameCancel_;
    QPushButton *action_, *otherAction_;
    QVBoxLayout *folderRows_;
};
}
