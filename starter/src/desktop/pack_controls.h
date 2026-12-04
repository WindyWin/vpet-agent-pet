#pragma once
#include <QString>
#include "packs/installer.h"
#include <functional>
class QWidget;
class QEvent;
namespace pet {
// A pack change the installer has staged for the next start: installed (new, or replacing a version) or removed.
struct PackChange {
    QString kind, id, name;
    QString pet; // For a plugin: the pet it extends.
    bool update = false, removed = false;
};
// Records that a restart is waiting (restart.h), then lets the pet window offer to use the pack at once
// (setPackChangeHandler). Without a live handler a plain message says to restart.
void packChanged(QWidget *parent, const PackChange &change);
void setPackChangeHandler(QObject *owner, std::function<void(QWidget *, const PackChange &)> handler);
// The status line for a staged change.
QString packQueuedText();
void reviewPack(QWidget *parent, const QString &path, std::unique_ptr<packs::Candidate> candidate, const QJsonObject &report = {});
void importPack(QWidget *parent, const QString &path);
QWidget *packControls(QWidget *parent, const QString &kind, std::function<void(const QString &, const QString &)> removed);
// Handles drag enter/drop for a widget accepting one local .agentpet file.
bool packDrop(QWidget *parent, QEvent *event);
}
