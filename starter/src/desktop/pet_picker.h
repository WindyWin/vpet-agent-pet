#pragma once
#include "animation/pet_library.h"
#include <QWidget>
#include <functional>

class QAbstractButton;
class QButtonGroup;
class QLabel;

namespace pet {
// Settings' Character row: a checkable preview tile per pet. A choice applies after a restart, which Settings offers
// (restart.h), so the picker takes the saved choice and running pet and notes the restart while they differ.
// Hidden with fewer than two pets unless the saved selection is unavailable.
class PetPicker : public QWidget {
    Q_OBJECT
public:
    PetPicker(const QVector<PetInfo> &pets, const QString &saved, const QString &running, QWidget *parent = nullptr,
              std::function<bool(const QString &)> save = {});
    QString selected() const { return selected_; }
signals:
    void chosen(const QString &id); // A tile other than the selected one was clicked, the selection changes.
private:
    void showNote();
    void label(QAbstractButton *tile);
    QAbstractButton *tile(const QString &id) const;
    const PetInfo *find(const QString &id) const;
    QVector<PetInfo> pets_;
    QString selected_, running_, unavailable_;
    QButtonGroup *group_;
    QLabel *note_;
};
}
