#include "pack_controls.h"
#include "desktop/restart.h"
#include "pack_preview.h"
#include "settings_layout.h"
#include "vpet_import.h"
#include <QJsonDocument>
#include <QPointer>
#include "source_browser.h"
#include "packs/installer.h"
#include "animation/pet_library.h"
#include <QComboBox>
#include <QCoreApplication>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDragEnterEvent>
#include <QDropEvent>
#include <QFileDialog>
#include <QLabel>
#include <QMessageBox>
#include <QMimeData>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QVBoxLayout>
#include <QUrl>
#include <QTimer>

namespace pet {
namespace {
struct Handler {
    QPointer<QObject> owner;
    std::function<void(QWidget *, const PackChange &)> offer;
};
Handler &handler() {
    static Handler value;
    return value;
}
}
void setPackChangeHandler(QObject *owner, std::function<void(QWidget *, const PackChange &)> offer) {
    handler() = {owner, std::move(offer)};
}
QString packQueuedText() {
    return QCoreApplication::translate("PackControls", "Pack change queued. Restart Agent Pet to apply it.");
}
namespace {
void message(QWidget *parent, const QString &text) {
    auto *box = new QMessageBox(QMessageBox::Information, QCoreApplication::translate("PackControls", "Pack installation"), text, QMessageBox::Ok, parent);
    box->setAttribute(Qt::WA_DeleteOnClose); box->setTextFormat(Qt::PlainText); box->open();
}
}
// Packs are applied while starting, so every staged change waits for a restart.
void packChanged(QWidget *parent, const PackChange &change) {
    restart::need(restart::Packs);
    if (auto &h = handler(); h.owner && h.offer) h.offer(parent, change);
    else if (parent) message(parent, packQueuedText());
}
static PackChange installedChange(const packs::Candidate &candidate) {
    const auto &m = candidate.metadata;
    return {m.value("kind").toString(), m.value("id").toString(), m.value("name").toString(), m.value("pet").toString(),
            !candidate.oldVersion.isEmpty(), false};
}
void importPack(QWidget *parent, const QString &path) {
    QString error; auto candidate = packs::inspect(path, error);
    if (!candidate) { message(parent, error); return; }
    reviewPack(parent, path, std::move(candidate));
}
void reviewPack(QWidget *parent, const QString &path, std::unique_ptr<packs::Candidate> candidate, const QJsonObject &report) {
    auto *dialog = new QDialog(parent); dialog->setAttribute(Qt::WA_DeleteOnClose); dialog->setWindowTitle(QCoreApplication::translate("PackControls", "Import pack")); dialog->resize(560, 520);
    auto *layout = new QVBoxLayout(dialog); const auto m = candidate->metadata;
    if (const auto image = packFolderPreview(candidate->folder); !image.isNull()) {
        auto *preview = new QLabel(dialog); preview->setObjectName("packImportPreview");
        preview->setAccessibleName(QCoreApplication::translate("PackControls", "Pack preview"));
        preview->setPixmap(image); preview->setAlignment(Qt::AlignCenter); layout->addWidget(preview);
    }
    auto *label = new QLabel(QCoreApplication::translate("PackControls", "Unverified local content: %1\n%2 by %3\nVersion: %4\nLicence: %5\nSource: %6")
        .arg(path, m.value("name").toString(), m.value("author").toString(), m.value("version").toString(), m.value("license").toString(), m.value("source").toString()), dialog);
    label->setTextFormat(Qt::PlainText); label->setWordWrap(true); layout->addWidget(label);
    if (!candidate->oldVersion.isEmpty()) {
        auto *replace = new QLabel(QCoreApplication::translate("PackControls", "Replace installed version %1 (%2) with %3. This also permits an equal version or a downgrade.")
            .arg(candidate->oldVersion, candidate->oldSource, m.value("version").toString()), dialog);
        replace->setTextFormat(Qt::PlainText); replace->setWordWrap(true); layout->addWidget(replace);
    }
    auto *terms = new QPlainTextEdit(candidate->terms, dialog); terms->setReadOnly(true); layout->addWidget(terms);
    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Cancel, dialog);
    auto *accept = buttons->addButton(QCoreApplication::translate("PackControls", "Accept terms and install"), QDialogButtonBox::AcceptRole);
    QObject::connect(accept, &QPushButton::clicked, dialog, &QDialog::accept);
    QObject::connect(buttons, &QDialogButtonBox::rejected, dialog, &QDialog::reject); layout->addWidget(buttons);
    if (!report.isEmpty()) {
        auto *conversion = new QPlainTextEdit(QString::fromUtf8(QJsonDocument(report).toJson()), dialog);
        conversion->setReadOnly(true); layout->insertWidget(layout->count() - 1, conversion);
    }
    auto shared = std::shared_ptr<packs::Candidate>(std::move(candidate));
    QObject::connect(dialog, &QDialog::accepted, dialog, [shared, owner = QPointer<QWidget>(parent)] {
        QString error;
        if (!packs::install(*shared, error)) { if (owner) message(owner, error); }
        else packChanged(owner, installedChange(*shared));
    });
    dialog->open();
}
QWidget *packControls(QWidget *parent, const QString &kind, std::function<void(const QString &, const QString &)> removed) {
    auto *widget = new QWidget(parent); auto *layout = new QVBoxLayout(widget);
    layout->setContentsMargins(0, 0, 0, 0);
    auto *browse = new QPushButton(QCoreApplication::translate("PackControls", "Browse pack sources…"), widget); layout->addWidget(browse);
    QObject::connect(browse, &QPushButton::clicked, widget, [widget, removed] {
        // The pet owns this separate window so rebuilding Settings cannot cancel it.
        auto *settings = widget->window();
        auto *owner = settings->parentWidget() ? settings->parentWidget() : settings;
        auto *browser = owner->findChild<SourceBrowser *>(QString(), Qt::FindDirectChildrenOnly);
        if (!browser) {
            browser = new SourceBrowser(owner);
            QObject::connect(browser, &SourceBrowser::packRemoved, owner, removed);
        }
        browser->show(); browser->raise(); browser->activateWindow();
    });
    auto *button = new QPushButton(QCoreApplication::translate("PackControls", "Import…"), widget); layout->addWidget(button);
    QObject::connect(button, &QPushButton::clicked, widget, [widget] {
        const auto path = QFileDialog::getOpenFileName(widget, QCoreApplication::translate("PackControls", "Import pack"), {}, QCoreApplication::translate("PackControls", "Agent Pet packs (*.agentpet)"));
        if (!path.isEmpty()) importPack(widget, path);
    });
    auto *maintenance = new QWidget(widget);
    auto *maintenanceLayout = new QVBoxLayout(maintenance);
    maintenanceLayout->setContentsMargins(16, 0, 0, 0);
    if (kind == "pet") {
        auto *mod = new QPushButton(QCoreApplication::translate("PackControls", "Import VPet mod…"), maintenance);
        maintenanceLayout->addWidget(mod);
        QObject::connect(mod, &QPushButton::clicked, widget, [widget] {
            auto *settings = widget->window();
            showVPetImport(settings->parentWidget() ? settings->parentWidget() : settings);
        });
    }
    auto *choices = new QComboBox(maintenance);
    choices->setAccessibleName(QCoreApplication::translate("PackControls", "Installed pack"));
    choices->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
    choices->setMinimumContentsLength(16);
    maintenanceLayout->addWidget(choices);
    auto &library = PetLibrary::shared();
    const auto sourceLabel = [&](const QString &id) {
        const auto origin = packs::packOrigin(kind, id);
        return origin.isEmpty() ? QCoreApplication::translate("PackControls", " — No source (manual updates only)")
            : QCoreApplication::translate("PackControls", " — Installed from a source");
    };
    if (kind == "pet") { for (const auto &p : library.pets()) if (!p.folder.isEmpty()) choices->addItem(QIcon(packPreview(p.preview)), p.name + " (" + p.id + ')' + sourceLabel(p.id), p.id); }
    else { for (const auto &p : library.plugins()) choices->addItem(p.name + " (" + p.id + ')' + sourceLabel(p.id), p.id); }
    choices->setVisible(choices->count() > 0);
    auto *remove = new QPushButton(QCoreApplication::translate("PackControls", "Remove installed pack…"), maintenance);
    remove->setVisible(choices->count() > 0);
    maintenanceLayout->addWidget(remove);
    QObject::connect(remove, &QPushButton::clicked, widget, [widget, choices, remove, kind, removed] {
        const auto id = choices->currentData().toString();
        QMessageBox confirm(QMessageBox::Question, QCoreApplication::translate("PackControls", "Remove pack"), QCoreApplication::translate("PackControls", "Remove %1? It is removed when Agent Pet restarts. Removing the selected pet switches to VPet.").arg(id), QMessageBox::Yes | QMessageBox::Cancel, widget);
        confirm.setTextFormat(Qt::PlainText); confirm.setDefaultButton(QMessageBox::Cancel);
        if (confirm.exec() != QMessageBox::Yes) return;
        QString error; if (!packs::remove(kind, id, error)) { message(widget, error); return; }
        removed(kind, id);
        choices->removeItem(choices->currentIndex());
        choices->setVisible(choices->count() > 0);
        remove->setVisible(choices->count() > 0);
        packChanged(widget, {kind, id, id, {}, false, true});
    });
    if (kind == "pet" || choices->count() > 0)
        layout->addWidget(settingsDisclosure(QCoreApplication::translate("PackControls", "Pack maintenance"), maintenance, widget));
    else maintenance->hide();
    return widget;
}
bool packDrop(QWidget *parent, QEvent *event) {
    if (event->type() != QEvent::DragEnter && event->type() != QEvent::Drop) return false;
    auto *drop = static_cast<QDropEvent *>(event);
    const auto urls = drop->mimeData()->urls();
    if (urls.size() != 1 || !urls[0].isLocalFile() || !urls[0].toLocalFile().endsWith(".agentpet", Qt::CaseInsensitive)) return false;
    drop->acceptProposedAction();
    if (event->type() == QEvent::Drop) {
        const auto path = urls[0].toLocalFile();
        QTimer::singleShot(0, parent, [parent, path] { importPack(parent, path); });
    }
    return true;
}
}
