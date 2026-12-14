#include "todo_note.h"
#include "conversation_text.h"
#include "todo/store.h"
#include <QBuffer>
#include <QDesktopServices>
#include <QDragEnterEvent>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QImageReader>
#include <QKeyEvent>
#include <QLabel>
#include <QMimeData>
#include <QProcess>
#include <QStandardPaths>
#include <QPushButton>
#include <QRegularExpression>
#include <QScrollArea>
#include <QScrollBar>
#include <QStackedWidget>
#include <QTextBrowser>
#include <QToolButton>
#include <QUrl>
#include <QVBoxLayout>

namespace pet {
namespace {
constexpr int longSide = 2560, maxBytes = 4 * 1024 * 1024, thumb = 64, maxThumbs = 24;

QStringList imageFiles(const QMimeData *data) {
    QStringList files;
    for (const auto &url : data->urls()) {
        if (!url.isLocalFile()) continue;
        const auto suffix = QFileInfo(url.toLocalFile()).suffix().toLatin1().toLower();
        if (QImageReader::supportedImageFormats().contains(suffix)) files << url.toLocalFile();
    }
    return files;
}
}

void openOutside(const QString &path) {
#ifdef Q_OS_LINUX
    // Not QDesktopServices: on Wayland, Qt asks the desktop portal, which asks "Open with" rather than using the
    // user's default program. xdg-open uses the default.
    if (const auto opener = QStandardPaths::findExecutable("xdg-open"); !opener.isEmpty()) {
        QProcess process;
        process.setProgram(opener);
        process.setArguments({path});
        // The pet's own choice of window system is not the viewer's.
        auto environment = QProcessEnvironment::systemEnvironment();
        environment.remove("QT_QPA_PLATFORM");
        environment.remove("AGENT_PET_LAYER_SHELL");
        process.setProcessEnvironment(environment);
        process.setStandardOutputFile(QProcess::nullDevice());
        process.setStandardErrorFile(QProcess::nullDevice());
        if (process.startDetached()) return;
    }
#endif
    QDesktopServices::openUrl(QUrl::fromLocalFile(path));
}
bool hasPictures(const QMimeData *data) {
    if (!data) return false;
    if (!imageFiles(data).isEmpty()) return true;
    if (!data->hasImage()) return false;
    // A spreadsheet's cells come with a picture of themselves; the words are what was meant. A browser's "copy
    // image" may come with the image's address.
    const auto words = data->text().trimmed();
    static const QRegularExpression address("^(https?|data|file):\\S*$");
    return words.isEmpty() || address.match(words).hasMatch();
}
QVector<QImage> pictures(const QMimeData *data) {
    QVector<QImage> images;
    if (!hasPictures(data)) return images;
    for (const auto &file : imageFiles(data)) {
        QImageReader reader(file);
        reader.setAutoTransform(true);
        const auto image = reader.read();
        if (!image.isNull()) images << image;
    }
    if (images.isEmpty() && data->hasImage()) {
        const auto image = qvariant_cast<QImage>(data->imageData());
        if (!image.isNull()) images << image;
    }
    return images;
}
QByteArray encodePicture(const QImage &image) {
    if (image.isNull()) return {};
    auto small = qMax(image.width(), image.height()) > longSide
        ? image.scaled(longSide, longSide, Qt::KeepAspectRatio, Qt::SmoothTransformation) : image;
    for (;;) {
        QByteArray png;
        QBuffer buffer(&png);
        buffer.open(QIODevice::WriteOnly);
        if (!small.save(&buffer, "PNG")) return {};
        if (png.size() <= maxBytes || qMin(small.width(), small.height()) <= 64) return png;
        small = small.scaled(small.size() * 0.8, Qt::KeepAspectRatio, Qt::SmoothTransformation);
    }
}

bool NoteEdit::canInsertFromMimeData(const QMimeData *data) const {
    return (!isReadOnly() && picture && hasPictures(data)) || QPlainTextEdit::canInsertFromMimeData(data);
}
void NoteEdit::insertFromMimeData(const QMimeData *data) {
    if (!isReadOnly() && picture) {
        const auto images = pictures(data);
        if (!images.isEmpty()) { picture(images); return; }
    }
    QPlainTextEdit::insertFromMimeData(data);
}

NotePage::NotePage(QWidget *parent) : QWidget(parent) {
    setAcceptDrops(true);
    auto *layout = new QVBoxLayout(this); layout->setContentsMargins(0, 0, 0, 0); layout->setSpacing(6);
    auto *top = new QHBoxLayout;
    back_ = new QPushButton(this); back_->setObjectName("todoNoteBack");
    edit_ = new QPushButton(this); edit_->setObjectName("todoNoteEdit");
    top->addWidget(back_); top->addStretch(1); top->addWidget(edit_);
    heading_ = new QLabel(this); heading_->setObjectName("todoNoteTitle");
    heading_->setWordWrap(true); heading_->setTextFormat(Qt::PlainText);
    auto bold = heading_->font(); bold.setBold(true); heading_->setFont(bold);
    views_ = new QStackedWidget(this);
    view_ = new QTextBrowser; view_->setObjectName("todoNoteView");
    view_->setOpenLinks(false); view_->setOpenExternalLinks(false);
    view_->setStyleSheet("QTextBrowser{color:#453324; background:#fffdf6; border:1px solid #d8c4a0; border-radius:8px; padding:4px;}");
    view_->viewport()->installEventFilter(this);
    view_->viewport()->setAcceptDrops(false); // The page takes drops.
    editor_ = new NoteEdit; editor_->setObjectName("todoNoteText");
    editor_->setTabChangesFocus(true);
    views_->addWidget(view_); views_->addWidget(editor_);
    strip_ = new QScrollArea(this); strip_->setObjectName("todoNotePictures");
    strip_->setFrameShape(QFrame::NoFrame); strip_->setWidgetResizable(true);
    strip_->setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    strip_->setStyleSheet("QScrollArea, QScrollArea > QWidget > QWidget{background:transparent;}");
    auto *row = new QWidget;
    stripLayout_ = new QHBoxLayout(row); stripLayout_->setContentsMargins(0, 0, 0, 0); stripLayout_->addStretch(1);
    strip_->setWidget(row);
    strip_->setFixedHeight(thumb + 16 + strip_->horizontalScrollBar()->sizeHint().height());
    layout->addLayout(top); layout->addWidget(heading_); layout->addWidget(views_, 1); layout->addWidget(strip_);
    connect(back_, &QPushButton::clicked, this, &NotePage::back);
    connect(edit_, &QPushButton::clicked, this, &NotePage::edit);
    connect(editor_, &QPlainTextEdit::textChanged, this, [this] {
        if (loading_) return;
        thumbnails();
        emit edited();
    });
    retranslate();
}
void NotePage::retranslate() {
    back_->setText(tr("Back"));
    edit_->setText(tr("Edit"));
    editor_->setPlaceholderText(tr("Add a note… (paste or drop a picture)"));
    editor_->setAccessibleName(tr("Note"));
    view_->setAccessibleName(tr("Note"));
}
void NotePage::open(const QString &title, const QString &note, const QString &folder) {
    folder_ = folder;
    heading_->setText(title);
    heading_->setToolTip(title);
    views_->setCurrentWidget(view_);
    strip_->hide();
    setNote(note);
    if (note.isEmpty()) edit();
}
QString NotePage::note() const { return editor_->toPlainText(); }
void NotePage::setNote(const QString &note) {
    loading_ = true;
    editor_->setPlainText(note);
    editor_->moveCursor(QTextCursor::End);
    loading_ = false;
    shown_ = {QString()}; // Read the thumbnails again.
    thumbnails();
    render();
    edit_->setVisible(!editing());
}
bool NotePage::editing() const { return views_->currentWidget() == editor_; }
void NotePage::edit() {
    views_->setCurrentWidget(editor_);
    edit_->hide();
    strip_->setVisible(!shown_.isEmpty());
    editor_->setFocus();
}
void NotePage::takeFocus() { views_->currentWidget()->setFocus(); }
void NotePage::insertLink(const QString &link) {
    if (!editing()) { edit(); editor_->moveCursor(QTextCursor::End); }
    auto cursor = editor_->textCursor();
    if (cursor.positionInBlock() > 0) { cursor.movePosition(QTextCursor::EndOfBlock); cursor.insertText("\n"); }
    cursor.insertText(link);
    editor_->setTextCursor(cursor);
}
QString NotePage::file(const QString &link) const {
    const auto path = todo::Store(folder_).imagePath(link);
    return !path.isEmpty() && QFileInfo(path).isFile() ? path : QString();
}
// The words, then the note's pictures as wide as the page. A picture from anywhere else is never loaded: it shows as
// its address (Qt would drop one without a description).
void NotePage::render() {
    static const QRegularExpression picture("!\\[[^\\]]*\\]\\(\\s*(?:<([^>\\n]*)>|([^)\\s]+))(?:\\s+\"[^\"\\n]*\")?\\s*\\)");
    auto text = note();
    for (auto m = picture.match(text); m.hasMatch();) {
        const bool shownBelow = !file(todo::linkedImages(m.captured()).value(0)).isEmpty();
        auto address = m.captured(1) + m.captured(2);
        const auto words = shownBelow ? QString() : "` " + address.remove('`').left(200) + " `";
        text.replace(m.capturedStart(), m.capturedLength(), words);
        m = picture.match(text, m.capturedStart() + words.size());
    }
    auto html = text.trimmed().isEmpty() ? QString() : conversation::markdownHtml(text);
    const int width = renderedWidth_ = pictureWidth();
    const qreal ratio = devicePixelRatioF();
    QVector<std::pair<QUrl, QImage>> images;
    QString below;
    for (int i = 0; i < shown_.size(); ++i) {
        QImageReader reader(file(shown_[i]));
        reader.setAutoTransform(true);
        const auto size = reader.size();
        // Never larger than the picture is.
        const int shownWidth = size.isValid() ? qMin(width, size.width()) : width;
        if (size.isValid() && size.width() > shownWidth * ratio)
            reader.setScaledSize(size.scaled(int(shownWidth * ratio), size.height(), Qt::KeepAspectRatio));
        auto image = reader.read();
        if (image.isNull()) continue;
        const QUrl address(QStringLiteral("picture:%1").arg(i));
        below += QStringLiteral("<p><a href=\"%1\"><img src=\"%1\" width=\"%2\" height=\"%3\"></a></p>")
                     .arg(address.toString()).arg(shownWidth).arg(qRound(double(shownWidth) * image.height() / image.width()));
        images.append({address, image});
    }
    view_->document()->clear(); // With it, the pictures of the last note.
    for (const auto &[address, image] : std::as_const(images)) view_->document()->addResource(QTextDocument::ImageResource, address, image);
    view_->setHtml(html + below);
}
int NotePage::pictureWidth() const {
    const auto *bar = view_->verticalScrollBar();
    const int inner = view_->viewport()->width() + (bar->isVisible() ? bar->width() : 0);
    return qMax(100, inner - bar->sizeHint().width() - 2 * int(view_->document()->documentMargin()) - 2);
}
void NotePage::thumbnails() {
    QStringList paths;
    for (const auto &path : todo::linkedImages(note()))
        if (!file(path).isEmpty() && paths.size() < maxThumbs) paths << path;
    if (paths == shown_) return;
    const bool had = !shown_.isEmpty() && !shown_.first().isEmpty();
    shown_ = paths;
    while (stripLayout_->count() > 1) {
        auto *item = stripLayout_->takeAt(0);
        if (auto *widget = item->widget()) { widget->hide(); widget->deleteLater(); }
        delete item;
    }
    for (const auto &path : std::as_const(paths)) {
        const auto full = file(path);
        QImageReader reader(full);
        reader.setAutoTransform(true);
        if (reader.size().isValid()) reader.setScaledSize(reader.size().scaled(thumb * 2, thumb * 2, Qt::KeepAspectRatio));
        const auto image = reader.read();
        if (image.isNull()) continue;
        auto *button = new QToolButton; button->setObjectName("todoThumbnail");
        button->setIcon(QIcon(QPixmap::fromImage(image))); button->setIconSize({thumb, thumb});
        const auto name = QFileInfo(full).fileName();
        button->setToolTip(name); button->setAccessibleName(tr("Picture %1").arg(name));
        connect(button, &QToolButton::clicked, this, [this, full] { emit openRequested(full); });
        stripLayout_->insertWidget(stripLayout_->count() - 1, button);
    }
    strip_->setVisible(editing() && !paths.isEmpty());
    if (had != !paths.isEmpty()) emit picturesChanged();
}
bool NotePage::eventFilter(QObject *watched, QEvent *event) {
    if (watched != view_->viewport()) return QWidget::eventFilter(watched, event);
    // The pictures follow the width. Not from inside the resize: replacing the document there crashes Qt.
    if (event->type() == QEvent::Resize && hasPictureFiles())
        QMetaObject::invokeMethod(this, [this] { if (pictureWidth() != renderedWidth_) render(); }, Qt::QueuedConnection);
    // A click on a picture opens it; one on the words edits them; a drag selects them.
    if (event->type() == QEvent::MouseButtonRelease) {
        const auto *mouse = static_cast<QMouseEvent *>(event);
        if (mouse->button() != Qt::LeftButton || view_->textCursor().hasSelection()) return false;
        const auto anchor = view_->anchorAt(mouse->position().toPoint());
        if (anchor.startsWith("picture:")) {
            const auto path = shown_.value(anchor.mid(8).toInt());
            if (!file(path).isEmpty()) emit openRequested(file(path));
        } else QMetaObject::invokeMethod(this, &NotePage::edit, Qt::QueuedConnection);
    }
    return QWidget::eventFilter(watched, event);
}
void NotePage::keyPressEvent(QKeyEvent *event) {
    // A paste while reading goes to the end of the note.
    if (!editing() && event->matches(QKeySequence::Paste)) {
        edit();
        editor_->moveCursor(QTextCursor::End);
        editor_->paste();
        return;
    }
    QWidget::keyPressEvent(event);
}
void NotePage::dragEnterEvent(QDragEnterEvent *event) {
    if (hasPictures(event->mimeData())) event->acceptProposedAction();
}
void NotePage::dropEvent(QDropEvent *event) {
    const auto images = pictures(event->mimeData());
    if (images.isEmpty()) return;
    event->acceptProposedAction();
    emit dropped(images);
}
}
