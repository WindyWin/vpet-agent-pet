#include "pet_picker.h"
#include "pack_preview.h"
#include <QButtonGroup>
#include <QHBoxLayout>
#include <QLabel>
#include <QScrollArea>
#include <QScrollBar>
#include <QToolButton>
#include <QVBoxLayout>
#include <algorithm>

namespace pet {
PetPicker::PetPicker(const QVector<PetInfo> &pets, const QString &saved, const QString &running, QWidget *parent,
                     std::function<bool(const QString &)> save)
    : QWidget(parent), pets_(pets), running_(running), group_(new QButtonGroup(this)), note_(new QLabel(this)) {
    setAccessibleName(tr("Pet character"));
    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    auto *scroll = new QScrollArea(this);
    scroll->setFrameShape(QFrame::NoFrame);
    scroll->setFocusPolicy(Qt::NoFocus);
    scroll->setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    scroll->setWidgetResizable(true);
    auto *strip = new QWidget;
    strip->setBackgroundRole(QPalette::Window);
    auto *tiles = new QHBoxLayout(strip);
    tiles->setContentsMargins(2, 2, 2, 2);
    scroll->setWidget(strip);
    layout->addWidget(scroll);
    // A saved choice this build does not know (from a newer version) shows the pet that runs instead.
    const bool known = std::any_of(pets.begin(), pets.end(), [&](const PetInfo &pet) { return pet.id == saved && pet.error.isEmpty(); });
    selected_ = known ? saved : running;
    if (!known && saved != running) {
        const auto *missing = find(saved);
        unavailable_ = tr("Pet %1 is unavailable: %2. Using %3 for this run.")
            .arg(saved, missing ? missing->error : tr("The pet is not installed."), running);
    }
    int index = 0;
    for (const auto &pet : pets) {
        auto *tile = new QToolButton(strip);
        tile->setCheckable(true);
        tile->setToolButtonStyle(Qt::ToolButtonTextUnderIcon);
        // A missing preview leaves a tile with just the name.
        if (const auto preview = pet.error.isEmpty() ? packPreview(pet.preview) : QPixmap(); !preview.isNull())
            tile->setIcon(QIcon(preview));
        tile->setIconSize({72, 72});
        tile->setMinimumHeight(96);
        tile->setAccessibleName(pet.name);
        tile->setProperty("pet", pet.id);
        tile->setProperty("petIndex", index++);
        tile->setEnabled(pet.error.isEmpty());
        tile->setStyleSheet("QToolButton:checked { border: 2px solid palette(highlight); border-radius: 6px; }");
        connect(tile, &QToolButton::toggled, this, [this, tile] { label(tile); });
        tile->setChecked(pet.id == selected_ && pet.error.isEmpty());
        label(tile);
        if (tile->isChecked()) setFocusProxy(tile);
        group_->addButton(tile);
        tiles->addWidget(tile);
    }
    tiles->addStretch();
    scroll->setFixedHeight(strip->sizeHint().height() + scroll->horizontalScrollBar()->sizeHint().height());
    note_->setTextFormat(Qt::PlainText); // The pet's name is shown as written.
    note_->setWordWrap(true);
    layout->addWidget(note_);
    connect(group_, &QButtonGroup::buttonClicked, this, [this, save = std::move(save)](QAbstractButton *button) {
        const auto id = button->property("pet").toString();
        if (id == selected_) {
            showNote();
            return;
        }
        if (save && !save(id)) {
            if (auto *previous = tile(selected_)) previous->setChecked(true);
            else {
                group_->setExclusive(false);
                button->setChecked(false);
                group_->setExclusive(true);
            }
            note_->setText(tr("Could not save the pet choice. Check the settings file and try again."));
            note_->show();
            return;
        }
        selected_ = id;
        unavailable_.clear();
        showNote();
        emit chosen(id);
    });
    showNote();
    if (pets.size() < 2 && unavailable_.isEmpty()) hide();
}
void PetPicker::showNote() {
    if (!unavailable_.isEmpty()) { note_->setText(unavailable_); note_->show(); return; }
    const auto *pet = find(selected_);
    note_->setVisible(selected_ != running_ && pet);
    if (!pet) return;
    // Settings shows a Restart now button below while the choice waits (restart.h).
    note_->setText(tr("%1 appears after Agent Pet restarts.").arg(pet->name));
}
const PetInfo *PetPicker::find(const QString &id) const {
    const auto pet = std::find_if(pets_.begin(), pets_.end(), [&](const PetInfo &pet) { return pet.id == id; });
    return pet == pets_.end() ? nullptr : &*pet;
}
QAbstractButton *PetPicker::tile(const QString &id) const {
    for (auto *button : group_->buttons()) if (button->property("pet").toString() == id) return button;
    return nullptr;
}
// Names are shown as written (`&&` is a literal `&`, not a mnemonic); the checked tile also carries a check mark,
// while the tooltip carries its artwork credit.
void PetPicker::label(QAbstractButton *tile) {
    const auto *pet = &pets_.at(tile->property("petIndex").toInt());
    const auto name = QString(pet->name).replace('&', "&&");
    //: A pet tile's label; %1 = the pet's name. Marks the chosen pet.
    tile->setText(tile->isChecked() ? tr("✓ %1").arg(name) : name);
    if (!pet->folder.isEmpty()) {
        tile->setText(tile->text() + "\n" + tr("Local"));
        tile->setToolTip(tr("Local · by %1 · %2").arg(pet->author.toHtmlEscaped(), pet->license.toHtmlEscaped())
                        + (pet->error.isEmpty() ? QString() : "<br>" + tr("Cannot be used: %1").arg(pet->error.toHtmlEscaped())));
        return;
    }
    // Tooltips detect rich text, so the author is escaped.
    tile->setToolTip(tr("by %1").arg(pet->author.toHtmlEscaped()));
}
}
