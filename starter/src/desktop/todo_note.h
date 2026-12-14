#pragma once
#include <QImage>
#include <QPlainTextEdit>
#include <QWidget>
#include <functional>

class QHBoxLayout;
class QLabel;
class QMimeData;
class QPushButton;
class QScrollArea;
class QStackedWidget;
class QTextBrowser;

namespace pet {
// The pictures a paste or a drop carries: dropped or copied image files, else image data when no words come with it.
bool hasPictures(const QMimeData *data);
QVector<QImage> pictures(const QMimeData *data);
// A picture as it is filed: PNG, at most 2560 px on the long side and 4 MiB.
QByteArray encodePicture(const QImage &image);

// Opens a file or folder in the program the desktop has for it.
void openOutside(const QString &path);

// Plain text that takes pictures too: a pasted or dropped one is handed to `picture`, which files and links it.
class NoteEdit : public QPlainTextEdit {
    Q_OBJECT
public:
    using QPlainTextEdit::QPlainTextEdit;
    std::function<void(const QVector<QImage> &)> picture;
protected:
    bool canInsertFromMimeData(const QMimeData *data) const override;
    void insertFromMimeData(const QMimeData *data) override;
};

// A task's note in the todo panel: formatted words with the pictures at full width below them until the words are
// clicked, then its Markdown with thumbnails. A click on a picture opens it outside.
class NotePage : public QWidget {
    Q_OBJECT
public:
    explicit NotePage(QWidget *parent = nullptr);
    // Pictures are only read from `folder`/images; anything else a note names is left as its address.
    void open(const QString &title, const QString &note, const QString &folder);
    QString note() const;
    void setNote(const QString &note); // The file's words, replacing what is shown.
    bool editing() const;
    void edit();
    void takeFocus(); // To the words, read or edited.
    void insertLink(const QString &link); // On a line of its own, where the cursor is.
    NoteEdit *editor() const { return editor_; }
    bool hasPictureFiles() const { return !shown_.value(0).isEmpty(); }
    void retranslate();
signals:
    void back();
    void edited(); // The user changed the words.
    void dropped(const QVector<QImage> &pictures);
    void openRequested(const QString &file);
    void picturesChanged(); // Some appeared or the last one went.
protected:
    bool eventFilter(QObject *watched, QEvent *event) override;
    void keyPressEvent(QKeyEvent *) override;
    void dragEnterEvent(QDragEnterEvent *) override;
    void dropEvent(QDropEvent *) override;
private:
    void render();
    void thumbnails();
    int pictureWidth() const; // The same with the scrollbar there or not, so that rendering settles.
    int renderedWidth_ = 0;
    QString file(const QString &link) const; // The file a link names, or empty.
    QString folder_;
    QStringList shown_; // The pictures on the thumbnails.
    bool loading_ = false;
    QPushButton *back_, *edit_;
    QLabel *heading_;
    QStackedWidget *views_;
    QTextBrowser *view_;
    NoteEdit *editor_;
    QScrollArea *strip_;
    QHBoxLayout *stripLayout_;
};
}
