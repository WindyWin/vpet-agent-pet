#pragma once
#include <QFrame>
#include <QStringList>
#include <QVector>

class QLabel;
class QLineEdit;
class QListWidget;

namespace pet {
// The list switcher (docs/adr/0068-todo-overview.md): a popup over the panel with a search box. It only says what
// was picked; the panel does it.
class TodoSwitcher : public QFrame {
    Q_OBJECT
public:
    struct Entry {
        QString slug, name, detail; // `detail`: a linked folder, the remote, or the slug.
        QStringList folders;
        int open = 0;
        bool overdue = false;
    };
    // Open goes to what is picked; Target only says where a new task goes, so it has neither the overview nor a
    // way to make a list.
    enum class Mode { Open, Target };
    explicit TodoSwitcher(QWidget *parent);
    // `lists` by name, the inbox last. `current` is the list on screen or aimed at, empty for the overview.
    void open(Mode mode, const QVector<Entry> &lists, const QString &latest, const QStringList &recent, const QString &current);
    Mode mode() const { return mode_; }
signals:
    void picked(const QString &slug);          // Empty: the overview.
    void createRequested(const QString &name); // Empty: ask for one.
protected:
    bool eventFilter(QObject *watched, QEvent *event) override;
private:
    void filter();
    void activate();
    void step(int by);
    Mode mode_ = Mode::Open;
    QVector<Entry> lists_;
    QString latest_, current_;
    QStringList recent_;
    QLineEdit *search_;
    QListWidget *rows_;
    QLabel *hint_;
};
}
