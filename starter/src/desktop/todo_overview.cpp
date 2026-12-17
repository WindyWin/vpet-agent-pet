// The overview page of the todo panel (docs/adr/0068-todo-overview.md): every list at once, the latest session's
// strip, the load line, and what the switcher is given.
#include "todo_panel.h"
#include "desktop/todo_composer.h"
#include "i18n/contexts.h"
#include "i18n/language.h"
#include "todo/schedule.h"
#include <QAction>
#include <QCollator>
#include <QDir>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QJsonObject>
#include <QLabel>
#include <QLocale>
#include <QMenu>
#include <QPainter>
#include <QPushButton>
#include <QSizePolicy>
#include <QStackedWidget>
#include <QToolButton>
#include <QVBoxLayout>

namespace pet {
namespace {
const QString emptyFold = QStringLiteral("*empty");

QString shortFolder(const QString &folder) {
    auto shown = QDir::toNativeSeparators(folder);
    const auto home = QDir::toNativeSeparators(QDir::homePath());
    if (shown == home || shown.startsWith(home + QDir::separator())) shown = "~" + shown.mid(home.size());
    return shown;
}
// The big tick of a list that is all done.
QPixmap tick(int side, qreal ratio) {
    QPixmap pixmap(QSize(side, side) * ratio);
    pixmap.setDevicePixelRatio(ratio);
    pixmap.fill(Qt::transparent);
    QPainter painter(&pixmap);
    painter.setRenderHint(QPainter::Antialiasing);
    painter.setPen(QPen(QColor("#8a4b12"), 2)); painter.setBrush(QColor("#f6dfb6"));
    painter.drawEllipse(QRectF(2, 2, side - 4, side - 4));
    painter.setPen(QPen(QColor("#453324"), 4, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
    painter.drawPolyline(QPolygonF{{side * 0.32, side * 0.52}, {side * 0.45, side * 0.65}, {side * 0.69, side * 0.37}});
    return pixmap;
}
}

void TodoPanel::makeOverviewParts(QVBoxLayout *layout) {
    sessionButton_ = new QPushButton; sessionButton_->setObjectName("todoSession");
    sessionButton_->setStyleSheet("QPushButton{color:#453324; background:#fffdf6; border:1px solid #d8c4a0; text-align:left;}"
                                  "QPushButton:hover, QPushButton:focus{background:#f3e3c3;}");
    layout->addWidget(sessionButton_);

    ask_ = new QWidget; ask_->setObjectName("todoAsk"); ask_->setAttribute(Qt::WA_StyledBackground);
    ask_->setStyleSheet("#todoAsk{background:#f6dfb6; border-radius:8px;} #todoAsk QToolButton{background:#fffdf6; min-height:24px;}"
                        "QPushButton{background:#fffdf6; border:1px solid #d8c4a0;} QPushButton#todoCreate{background:#ecd3a5;}"
                        "QPushButton:hover, QPushButton:focus{background:#f3e3c3; border-color:#8a4b12;}");
    auto *buttons = new QHBoxLayout(ask_); buttons->setContentsMargins(8, 4, 4, 4); buttons->setSpacing(4);
    askText_ = new QLabel; askText_->setObjectName("todoAskText"); askText_->setTextFormat(Qt::PlainText);
    askText_->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    create_ = new QPushButton; create_->setObjectName("todoCreate");
    join_ = new QPushButton; join_->setObjectName("todoJoin");
    askMore_ = new QToolButton; askMore_->setObjectName("todoAskMore"); askMore_->setText(QStringLiteral("⋯"));
    askMore_->setPopupMode(QToolButton::InstantPopup);
    auto *more = new QMenu(askMore_);
    never_ = more->addAction(QString()); never_->setObjectName("todoNever");
    askMore_->setMenu(more);
    later_ = new QToolButton; later_->setObjectName("todoNotNow"); later_->setText(QStringLiteral("✕"));
    buttons->addWidget(askText_, 1);
    buttons->addWidget(create_); buttons->addWidget(join_);
    buttons->addWidget(askMore_); buttons->addWidget(later_);
    layout->addWidget(ask_);

    filter_ = new QWidget;
    auto *filter = new QHBoxLayout(filter_); filter->setContentsMargins(0, 0, 0, 0); filter->setSpacing(0);
    allTasks_ = new QPushButton; allTasks_->setObjectName("tab"); allTasks_->setProperty("filter", "all");
    urgentTasks_ = new QPushButton; urgentTasks_->setObjectName("tab"); urgentTasks_->setProperty("filter", "urgent");
    for (auto *button : {allTasks_, urgentTasks_}) { button->setCheckable(true); filter->addWidget(button, 1); }
    layout->addWidget(filter_);

    nudgeRow_ = new QWidget;
    auto *nudge = new QHBoxLayout(nudgeRow_); nudge->setContentsMargins(4, 0, 0, 0);
    nudge_ = new QLabel; nudge_->setObjectName("todoNudge"); nudge_->setWordWrap(true); nudge_->setTextFormat(Qt::PlainText);
    nudge_->setStyleSheet("color:#7a6450; font-style:italic;");
    nudgeClose_ = new QToolButton; nudgeClose_->setObjectName("todoNudgeClose"); nudgeClose_->setText(QStringLiteral("✕"));
    nudge->addWidget(nudge_, 1); nudge->addWidget(nudgeClose_);
    layout->addWidget(nudgeRow_);

    doneMark_ = new QLabel; doneMark_->setAlignment(Qt::AlignCenter); doneMark_->setPixmap(tick(56, devicePixelRatioF()));
    banner_ = new QLabel; banner_->setObjectName("todoBanner"); banner_->setAlignment(Qt::AlignCenter);
    banner_->setWordWrap(true); banner_->setStyleSheet("font-weight:700; padding:4px;");
    layout->addWidget(doneMark_); layout->addWidget(banner_);
    for (QWidget *part : {static_cast<QWidget *>(sessionButton_), ask_, nudgeRow_,
                          static_cast<QWidget *>(doneMark_), static_cast<QWidget *>(banner_), filter_}) part->hide();

    const auto show = [this](bool only) {
        urgent_ = only;
        shown_.clear();
        refresh();
    };
    connect(allTasks_, &QPushButton::clicked, this, [show] { show(false); });
    connect(urgentTasks_, &QPushButton::clicked, this, [show] { show(true); });
    connect(sessionButton_, &QPushButton::clicked, this, [this] { if (showList(session_)) present(); });
    // Until the next level, for the rest of the day.
    connect(nudgeClose_, &QToolButton::clicked, this, [this] {
        const int level = nudgeRow_->property("level").toInt();
        todo::changeState(store_.folder(), [&](QJsonObject &state) {
            state.insert("nudge_dismissed", QJsonObject{{"day", now().date().toString(Qt::ISODate)}, {"level", level}});
        });
        nudgeRow_->hide();
    });
}
void TodoPanel::retranslateOverview() {
    join_->setText(tr("Link to…"));
    join_->setToolTip(tr("Add the folder to an existing list"));
    askMore_->setToolTip(tr("More")); askMore_->setAccessibleName(tr("More"));
    never_->setText(tr("Never for this folder"));
    later_->setToolTip(tr("Not now")); later_->setAccessibleName(tr("Not now"));
    nudgeClose_->setToolTip(tr("Hide until tomorrow")); nudgeClose_->setAccessibleName(tr("Hide until tomorrow"));
}
void TodoPanel::updateStrip() {
    // These are parts of the main page, so another page covers them without their being hidden.
    const bool question = overview_ && session_.isEmpty() && !asked_.folder.isEmpty();
    sessionButton_->setVisible(overview_ && !session_.isEmpty());
    ask_->setVisible(question);
    if (!session_.isEmpty()) {
        const auto name = nameOf(session_);
        const auto words = tr("Latest session: %1").arg(name);
        sessionButton_->setText(sessionButton_->fontMetrics().elidedText(words, Qt::ElideRight, 320) + QStringLiteral("  ›"));
        sessionButton_->setToolTip(tr("Open %1").arg(name));
        sessionButton_->setAccessibleName(words);
    }
    if (question) {
        // One row: the folder's name here, its whole path on hover.
        const auto folder = QFileInfo(asked_.home()).fileName();
        const auto question = tr("The session in %1 has no list").arg(shortFolder(asked_.home()));
        askText_->setText(askText_->fontMetrics().elidedText(tr("%1: no list yet").arg(folder), Qt::ElideMiddle, 130));
        askText_->setToolTip(question);
        askText_->setAccessibleName(question);
        create_->setText(tr("Create"));
        //: %1 = the folder's name, which the new list takes
        create_->setAccessibleName(tr("Create “%1”").arg(folder));
        create_->setToolTip(tr("Create “%1”").arg(folder));
    }
    if (!overview_) { nudgeRow_->hide(); doneMark_->hide(); banner_->hide(); filter_->hide(); }
}
void TodoPanel::updateNudge(int open) {
    const int level = overview_ ? loadLevel(open) : 0;
    const auto today = now().date();
    const auto dismissed = level ? todo::readState(store_.folder()).value("nudge_dismissed").toObject() : QJsonObject();
    if (!level || (dismissed.value("day").toString() == today.toString(Qt::ISODate) && dismissed.value("level").toInt() >= level)) {
        nudgeRow_->hide();
        return;
    }
    const QStringList lines = level == 1
        ? QStringList{Pet::tr("%1 open tasks. Are you really going to do them all?"),
                      Pet::tr("This list is longer than my tail already: %1 tasks."),
                      Pet::tr("%1 things are waiting. Which one comes first?"),
                      Pet::tr("%1 open tasks. Some of them may just be dreams by now.")}
        : QStringList{Pet::tr("%1 tasks! Shall I make you a coffee?"),
                      Pet::tr("%1 tasks. This may take until next year. Pick three for today?"),
                      Pet::tr("%1 open tasks. I get tired just looking at them."),
                      Pet::tr("%1 tasks have piled up. One small one first?")};
    // The same line all day.
    nudge_->setText(lines[(today.toJulianDay() + level) % lines.size()].arg(open));
    nudgeRow_->setProperty("level", level);
    nudgeRow_->show();
}
// The two buttons show only while something needs attention; with nothing left that does, everything shows again.
void TodoPanel::updateFilter(const Documents &documents, const QDateTime &time) {
    int open = 0, pressing = 0;
    bool late = false;
    for (const auto &[slug, document] : documents) {
        open += document.openCount();
        for (const auto &group : document.groups())
            for (const auto &task : group.tasks) {
                pressing += urgent(task, time);
                late = late || (!task.done && task.due.overdue(time));
            }
    }
    if (overview_ && !pressing) urgent_ = false;
    filter_->setVisible(overview_ && pressing > 0);
    allTasks_->setText(tr("All %1").arg(open));
    allTasks_->setChecked(!urgent_);
    urgentTasks_->setText(tr("Needs attention %1").arg(pressing));
    urgentTasks_->setChecked(urgent_);
    urgentTasks_->setStyleSheet(late ? "color:#9a4a00;" : "");
}
void TodoPanel::updateTarget() { composer_->setTarget(overview_ ? nameOf(target_) : QString()); }
QVector<todo::ListInfo> TodoPanel::sortedLists() const {
    auto lists = store_.index().lists;
    QCollator collator{QLocale(i18n::installed() == i18n::Language::Vietnamese ? QLocale::Vietnamese : QLocale::English)};
    collator.setCaseSensitivity(Qt::CaseInsensitive);
    std::stable_sort(lists.begin(), lists.end(), [&](const todo::ListInfo &a, const todo::ListInfo &b) {
        return collator.compare(a.name, b.name) < 0;
    });
    return lists;
}
void TodoPanel::buildOverview(const Documents &documents, const QDateTime &time) {
    const auto row = [](QTreeWidgetItem *item, TodoTree::Kind kind, const QString &text, const QString &slug, const QString &group = {}) {
        item->setText(0, text);
        item->setData(0, TodoTree::KindRole, kind); item->setData(0, TodoTree::HeaderRole, true);
        item->setData(0, TodoTree::SlugRole, slug); item->setData(0, TodoTree::GroupRole, group);
        const bool picked = kind == TodoTree::Project || kind == TodoTree::Fold || kind == TodoTree::EmptyList;
        item->setFlags(picked ? Qt::ItemIsEnabled | Qt::ItemIsSelectable : Qt::NoItemFlags);
        return item;
    };
    const auto spoken = [this](QTreeWidgetItem *item, const QString &name, int open) {
        item->setData(0, TodoTree::CountRole, open);
        item->setData(0, Qt::AccessibleTextRole, tr("%1, open tasks: %2").arg(name).arg(open));
    };
    // The latest session's list first, then by name, the inbox last.
    Documents order = documents;
    std::stable_partition(order.begin(), order.end(), [this](const auto &entry) { return entry.first == session_; });
    int open = 0;
    for (const auto &[slug, document] : std::as_const(order)) open += document.openCount();
    if (!open) {
        const bool nothing = documents.size() == 1 && !QFileInfo::exists(store_.path(todo::Store::inbox));
        banner_->setText(nothing ? tr("No tasks yet. Write the first one below.") : tr("All done"));
        banner_->show();
        if (nothing) return;
        doneMark_->show();
        for (const auto &[slug, document] : std::as_const(order)) {
            const auto name = nameOf(slug);
            spoken(row(new QTreeWidgetItem(tree_), TodoTree::EmptyList, name, slug), name, 0);
        }
        return;
    }
    QStringList empty;
    for (const auto &[slug, document] : std::as_const(order)) {
        int count = document.openCount();
        if (urgent_) {
            count = 0;
            for (const auto &group : document.groups())
                for (const auto &task : group.tasks) count += urgent(task, time);
            if (!count) continue;
        }
        if (!count && slug != session_) { empty << slug; continue; }
        const auto name = nameOf(slug);
        auto *project = row(new QTreeWidgetItem(tree_), TodoTree::Project, name, slug);
        spoken(project, name, count);
        QVector<const todo::Group *> groups; // Those with something to do.
        for (const auto &group : document.groups())
            if (!group.done && std::any_of(group.tasks.begin(), group.tasks.end(), [](const todo::Task &t) { return !t.done; }))
                groups << &group;
        bool late = false;
        for (const auto *group : std::as_const(groups)) {
            if (urgent_ && std::none_of(group->tasks.begin(), group->tasks.end(), [&](const todo::Task &t) { return urgent(t, time); }))
                continue;
            if (groups.size() > 1 && !group->name.isEmpty())
                row(new QTreeWidgetItem(project), TodoTree::Label, group->name, slug, group->name);
            for (const auto &[task, nth] : ordered(*group, time)) {
                if (task.done || (urgent_ && !urgent(task, time))) continue;
                auto *item = new QTreeWidgetItem(project);
                fillTask(item, slug, group->name, task, nth, time);
                item->setFlags(Qt::ItemIsEnabled | Qt::ItemIsSelectable);
                fillSubtasks(item, slug, group->name, task, nth);
                late = late || task.due.overdue(time);
            }
        }
        if (groups.isEmpty()) row(new QTreeWidgetItem(project), TodoTree::Hint, tr("No tasks yet"), slug);
        project->setData(0, TodoTree::UrgencyRole, late ? TodoTree::Overdue : TodoTree::Later);
        project->setExpanded(!collapsed_.contains(slug + '/'));
    }
    if (empty.isEmpty()) return;
    auto *fold = row(new QTreeWidgetItem(tree_), TodoTree::Fold, tr("Empty lists (%1)").arg(empty.size()), {}, emptyFold);
    for (const auto &slug : std::as_const(empty)) {
        const auto name = nameOf(slug);
        spoken(row(new QTreeWidgetItem(fold), TodoTree::EmptyList, name, slug), name, 0);
    }
    fold->setExpanded(expandedDone_.contains('/' + emptyFold));
}
QVector<TodoSwitcher::Entry> TodoPanel::entries() const {
    auto lists = sortedLists();
    lists.append({todo::Store::inbox, {}, {}, {}});
    const auto time = now();
    QVector<TodoSwitcher::Entry> entries;
    for (const auto &list : std::as_const(lists)) {
        TodoSwitcher::Entry entry{list.slug, nameOf(list.slug), list.slug, list.folders};
        if (!list.folders.isEmpty()) entry.detail = shortFolder(list.folders.first());
        else if (!list.remote.isEmpty()) entry.detail = list.remote;
        const auto document = store_.load(list.slug);
        entry.open = document.openCount();
        for (const auto &group : document.groups())
            for (const auto &task : group.tasks) entry.overdue = entry.overdue || (!task.done && task.due.overdue(time));
        entries.append(entry);
    }
    return entries;
}
void TodoPanel::openSwitcher(TodoSwitcher::Mode mode) {
    const auto current = mode == TodoSwitcher::Mode::Target ? target_ : list();
    switcher_->setFixedWidth(width() - 24);
    switcher_->move(mapToGlobal(QPoint(12, picker_->geometry().bottom() + 4)));
    switcher_->open(mode, entries(), session_, todo::recentLists(store_), current);
}
void TodoPanel::create(const QString &name) {
    if (name.isEmpty()) {
        leaveNote();
        if (pages_->currentIndex() == Lists) askName(Name::New);
        return;
    }
    const auto slug = store_.create(name);
    if (slug.isEmpty()) { report(tr("Could not create the list.")); return; }
    leaveNote();
    showList(slug);
    present();
    emit changed(); emit linked();
}
void TodoPanel::createForFolder() {
    const auto slug = store_.create(QFileInfo(asked_.home()).fileName(), asked_);
    if (slug.isEmpty()) { report(tr("Could not create the list.")); return; }
    showList(slug);
    present();
    emit changed(); emit linked();
}
void TodoPanel::joinFolder() {
    QMenu menu(this);
    for (const auto &entry : sortedLists()) menu.addAction(entry.name)->setData(entry.slug);
    if (menu.isEmpty()) menu.addAction(tr("No lists yet"))->setEnabled(false);
    const auto *chosen = menu.exec(join_->mapToGlobal(join_->rect().bottomLeft()));
    if (!chosen || chosen->data().isNull()) return;
    const auto slug = chosen->data().toString();
    if (!store_.link(slug, asked_.folder)) { report(tr("Could not link the folder.")); return; }
    showList(slug);
    present();
    emit changed(); emit linked();
}
}
