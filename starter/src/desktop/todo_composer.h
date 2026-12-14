#pragma once
#include "todo/due.h"
#include <QDateTime>
#include <QImage>
#include <QWidget>
#include <functional>

class QAction;
class QCalendarWidget;
class QHBoxLayout;
class QLineEdit;
class QMenu;
class QPushButton;
class QScrollArea;
class QToolButton;

namespace pet {
class NoteEdit;

// "Today 15:00", "Yesterday", "Fri", "18 Dec", in the interface's language.
QString dueLabel(const todo::Due &due, QDate today);

// Where a new task is written (docs/adr/0066-todo-lists.md): a box whose first line is the title and the rest its
// note, pictures pasted or dropped into it, and an optional day and time. + or Ctrl+Enter adds it.
class TodoComposer : public QWidget {
    Q_OBJECT
public:
    explicit TodoComposer(QWidget *parent = nullptr);
    std::function<QDateTime()> now;
    NoteEdit *input() const;
    bool isEmpty() const; // No words and no pictures.
    QString title() const; // The first line with words.
    QString note() const;  // The lines after it.
    // The first line as the task gets it: shorthands made into dates, and the picked day and time in place of any.
    QString taskText() const;
    bool timeUnreadable() const; // Something in the time field that is not a time of day.
    QVector<QImage> pictures() const { return pictures_; }
    void addPictures(const QVector<QImage> &pictures);
    void setDate(QDate date); // Invalid: no date.
    QDate date() const { return date_; }
    void clear();
    void refresh(); // The date's words follow the clock.
    void retranslate();
    void focus();
    void setTarget(const QString &list); // "Into: <list>" above the box; empty hides it.
signals:
    void submitted();
    void targetRequested();
protected:
    bool eventFilter(QObject *watched, QEvent *event) override;
    void keyPressEvent(QKeyEvent *) override;
    void dragEnterEvent(QDragEnterEvent *) override;
    void dropEvent(QDropEvent *) override;
    void resizeEvent(QResizeEvent *) override;
private:
    QTime time() const;
    void grow(); // The box is as tall as what is in it, up to a few lines.
    void thumbnails();
    QDate date_;
    QString targetName_;
    QToolButton *target_;
    QVector<QImage> pictures_;
    NoteEdit *input_;
    QScrollArea *strip_;
    QHBoxLayout *stripLayout_;
    QToolButton *day_;
    QMenu *days_;
    QAction *today_, *tomorrow_, *nextWeek_, *noDate_;
    QMenu *other_;
    QCalendarWidget *calendar_;
    QLineEdit *time_;
    QPushButton *add_;
};
}
