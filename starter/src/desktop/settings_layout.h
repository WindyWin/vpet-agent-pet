#pragma once

#include <QApplication>
#include <QComboBox>
#include <QDialog>
#include <QFormLayout>
#include <QFrame>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QIcon>
#include <QLabel>
#include <QListWidget>
#include <QResizeEvent>
#include <QScrollArea>
#include <QStackedWidget>
#include <QToolButton>
#include <QVBoxLayout>

namespace pet {

class SettingsDialog : public QDialog {
public:
    explicit SettingsDialog(QWidget *parent) : QDialog(parent), dark_(usesDarkPalette()) {
        setObjectName("agentPetSettings");
        setWindowIcon(QIcon(":/packaging/agent-pet.png"));
        applyTheme();
    }

protected:
    void changeEvent(QEvent *event) override {
        QDialog::changeEvent(event);
        if (event->type() == QEvent::PaletteChange || event->type() == QEvent::ApplicationPaletteChange) {
            const bool dark = usesDarkPalette();
            if (dark_ != dark) {
                dark_ = dark;
                applyTheme();
            }
        }
    }

private:
    static bool usesDarkPalette() {
        return qGray(QApplication::palette().color(QPalette::Window).rgb()) < 128;
    }

    void applyTheme() {
        const QString canvas = dark_ ? "#1d1b26" : "#f6f5fa";
        const QString panel = dark_ ? "#282535" : "#ffffff";
        const QString sidebar = dark_ ? "#242032" : "#eeebfa";
        const QString border = dark_ ? "#48415a" : "#ded9eb";
        const QString selected = dark_ ? "#3b315a" : "#e1d9ff";
        const QString accent = dark_ ? "#c9b7ff" : "#5738b6";
        const QString onAccent = dark_ ? "#241a38" : "#ffffff";
        const QString artwork = dark_ ? "#41332e" : "#fff1d7";
        const QString scrollThumb = dark_ ? "#8a7da4" : "#827698";

        setStyleSheet(QStringLiteral(R"(
            QDialog#agentPetSettings, QWidget#settingsPageContent, QWidget#settingsPageViewport { background: %1; }
            QFrame#settingsSidebar { background: %3; border: 1px solid %4; border-radius: 12px; }
            QLabel#settingsLogo, QLabel#settingsPetArt { background: %8; border-radius: 9px; }
            QListWidget#settingsNavigation { background: transparent; border: none; }
            QListWidget#settingsNavigation::item { min-height: 24px; padding: 6px 9px; border-radius: 6px; }
            QListWidget#settingsNavigation::item:hover:!selected { background: %2; }
            QListWidget#settingsNavigation::item:selected { background: %5; color: %6; border-left: 3px solid %6; padding-left: 6px; }
            QComboBox#settingsPageSelector { padding: 5px 8px; min-height: 23px; }
            QGroupBox[settingsCard="true"] { background: %2; border: 1px solid %4; border-radius: 10px; padding: 24px 4px 3px; }
            QWidget#settingsPluginPacks { background: %2; border: 1px solid %4; border-radius: 10px; }
            QGroupBox[settingsCard="true"]::title { subcontrol-origin: padding; subcontrol-position: top left; left: 12px; top: 8px; font-weight: bold; }
            QScrollArea#settingsPageScroll QScrollBar:vertical { background: %1; width: 12px; }
            QScrollArea#settingsPageScroll QScrollBar::handle:vertical { background: %9; min-height: 26px; border: 3px solid %1; border-radius: 6px; }
            QScrollArea#settingsPageScroll QScrollBar::handle:vertical:hover { background: %6; }
            QScrollArea#settingsPageScroll QScrollBar::add-line:vertical,
            QScrollArea#settingsPageScroll QScrollBar::sub-line:vertical { height: 0px; }
            QScrollArea#settingsPageScroll QScrollBar::add-page:vertical,
            QScrollArea#settingsPageScroll QScrollBar::sub-page:vertical { background: transparent; }
            QFrame#settingsDivider { background: %4; border: none; }
            QFrame#restartBar { background: %5; border: 1px solid %4; border-radius: 9px; }
            QPushButton#settingsClose, QPushButton#restartNow { min-width: 64px; min-height: 24px; padding: 3px 12px; border-radius: 7px; }
            QPushButton#settingsClose { background: %2; border: 1px solid %4; }
            QPushButton#settingsClose:hover { background: %3; }
            QPushButton#settingsClose:focus { border-color: %6; }
            QPushButton#restartNow { background: %6; color: %7; border: 1px solid %6; }
            QPushButton#restartNow:focus { border-color: %7; }
        )").arg(canvas, panel, sidebar, border, selected, accent, onAccent, artwork, scrollThumb));
    }

    bool dark_;
};

class SettingsPages : public QWidget {
public:
    SettingsPages(const QString &navigationLabel, QWidget *parent)
        : QWidget(parent), layout_(new QHBoxLayout(this)), sidebar_(new QFrame(this)), navigation_(new QListWidget(sidebar_)),
          compactBar_(new QWidget(this)), selector_(new QComboBox(compactBar_)), stack_(new QStackedWidget(this)) {
        layout_->setContentsMargins(0, 0, 0, 0);
        layout_->setSpacing(16);
        sidebar_->setObjectName("settingsSidebar");
        auto *side = new QVBoxLayout(sidebar_);
        side->setContentsMargins(9, 12, 9, 9);
        side->setSpacing(12);
        auto *brand = new QHBoxLayout;
        brand->setContentsMargins(3, 0, 0, 0);
        brand->setSpacing(8);
        brand->addWidget(logo(sidebar_));
        auto *name = new QLabel("Agent Pet", sidebar_);
        auto font = name->font();
        font.setBold(true);
        name->setFont(font);
        brand->addWidget(name, 1);
        side->addLayout(brand);
        side->addWidget(navigation_, 1);
        navigation_->setObjectName("settingsNavigation");
        navigation_->setAccessibleName(navigationLabel);
        navigation_->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        navigation_->setSpacing(2);
        selector_->setAccessibleName(navigationLabel);
        selector_->setObjectName("settingsPageSelector");
        auto *compact = new QHBoxLayout(compactBar_);
        compact->setContentsMargins(0, 0, 0, 0);
        compact->setSpacing(8);
        compact->addWidget(logo(compactBar_));
        compact->addWidget(selector_, 1);
        compactBar_->hide();
        layout_->addWidget(sidebar_);
        layout_->addWidget(compactBar_);
        layout_->addWidget(stack_, 1);
        connect(navigation_, &QListWidget::currentRowChanged, stack_, &QStackedWidget::setCurrentIndex);
        connect(navigation_, &QListWidget::currentRowChanged, selector_, &QComboBox::setCurrentIndex);
        connect(selector_, &QComboBox::activated, navigation_, qOverload<int>(&QListWidget::setCurrentRow));
    }

    QFormLayout *addPage(const QString &title) {
        auto *page = new QWidget(stack_);
        auto *column = new QVBoxLayout(page);
        column->setContentsMargins(2, 0, 0, 0);
        column->setSpacing(8);
        auto *heading = new QLabel(title, page);
        heading->setObjectName("settingsPageTitle");
        auto font = heading->font();
        font.setBold(true);
        if (font.pointSizeF() > 0) font.setPointSizeF(font.pointSizeF() + 7);
        else font.setPixelSize(font.pixelSize() + 8);
        heading->setFont(font);
        column->addWidget(heading);

        auto *scroll = new QScrollArea(page);
        scroll->setObjectName("settingsPageScroll");
        scroll->setAccessibleName(title);
        scroll->setFrameShape(QFrame::NoFrame);
        scroll->setFocusPolicy(Qt::NoFocus);
        scroll->setWidgetResizable(true);
        scroll->viewport()->setObjectName("settingsPageViewport");
        auto *content = new QWidget;
        content->setObjectName("settingsPageContent");
        content->setBackgroundRole(QPalette::Window);
        auto *form = new QFormLayout(content);
        form->setContentsMargins(0, 4, 10, 12);
        form->setVerticalSpacing(12);
        form->setRowWrapPolicy(QFormLayout::WrapLongRows);
        form->setFieldGrowthPolicy(QFormLayout::ExpandingFieldsGrow);
        scroll->setWidget(content);
        column->addWidget(scroll, 1);
        stack_->addWidget(page);
        navigation_->addItem(title);
        selector_->addItem(title);
        sidebar_->setFixedWidth(qMax(164, navigation_->sizeHintForColumn(0) + 25));
        return form;
    }

    QListWidget *navigation() const { return navigation_; }

protected:
    void resizeEvent(QResizeEvent *event) override {
        QWidget::resizeEvent(event);
        const bool compact = event->size().width() < sidebar_->width() + 430;
        if (compact == (layout_->direction() == QBoxLayout::TopToBottom)) return;
        const bool moveFocus = compact ? navigation_->hasFocus() : selector_->hasFocus();
        layout_->setDirection(compact ? QBoxLayout::TopToBottom : QBoxLayout::LeftToRight);
        compactBar_->setVisible(compact);
        sidebar_->setVisible(!compact);
        for (auto *heading : stack_->findChildren<QLabel *>("settingsPageTitle")) heading->setVisible(!compact);
        if (moveFocus) {
            QWidget *focus = compact ? static_cast<QWidget *>(selector_) : navigation_;
            focus->setFocus();
        }
    }

private:
    static QLabel *logo(QWidget *parent) {
        auto *mark = new QLabel(parent);
        mark->setObjectName("settingsLogo");
        mark->setFixedSize(36, 36);
        mark->setAlignment(Qt::AlignCenter);
        mark->setPixmap(parent->window()->windowIcon().pixmap(QSize(28, 28), parent->devicePixelRatioF()));
        return mark;
    }

    QBoxLayout *layout_;
    QFrame *sidebar_;
    QListWidget *navigation_;
    QWidget *compactBar_;
    QComboBox *selector_;
    QStackedWidget *stack_;
};

inline QFormLayout *settingsSection(QFormLayout *page, const QString &title) {
    auto *section = new QGroupBox(title, page->parentWidget());
    section->setProperty("settingsCard", true);
    auto *form = new QFormLayout(section);
    form->setVerticalSpacing(9);
    form->setRowWrapPolicy(QFormLayout::WrapLongRows);
    form->setFieldGrowthPolicy(QFormLayout::ExpandingFieldsGrow);
    page->addRow(section);
    return form;
}

inline QLabel *settingsNote(const QString &text, QWidget *parent) {
    auto *label = new QLabel(text, parent);
    label->setTextFormat(Qt::PlainText);
    label->setWordWrap(true);
    return label;
}

inline void addSettingsChoice(QFormLayout *form, const QString &label, QComboBox *choice, const QStringList &descriptions) {
    auto *note = settingsNote(descriptions.value(choice->currentIndex()), form->parentWidget());
    auto policy = note->sizePolicy();
    policy.setHorizontalPolicy(QSizePolicy::Expanding);
    note->setSizePolicy(policy);
    choice->setAccessibleDescription(note->text());
    form->addRow(label, choice);
    form->addRow(QString(), note);
    QObject::connect(choice, &QComboBox::currentIndexChanged, note, [note, choice, descriptions](int index) {
        note->setText(descriptions.value(index));
        choice->setAccessibleDescription(note->text());
    });
}

inline QWidget *settingsDisclosure(const QString &title, QWidget *content, QWidget *parent) {
    auto *container = new QWidget(parent);
    auto *layout = new QVBoxLayout(container);
    layout->setContentsMargins(0, 0, 0, 0);
    auto *button = new QToolButton(container);
    button->setText(title);
    button->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
    button->setArrowType(Qt::RightArrow);
    button->setCheckable(true);
    button->setFocusPolicy(Qt::StrongFocus);
    layout->addWidget(button, 0, Qt::AlignLeft);
    layout->addWidget(content);
    content->hide();
    QObject::connect(button, &QToolButton::toggled, content, [button, content](bool open) {
        button->setArrowType(open ? Qt::DownArrow : Qt::RightArrow);
        content->setVisible(open);
    });
    return container;
}
}
