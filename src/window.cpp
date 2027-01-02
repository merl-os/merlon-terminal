#include "window.h"
#include "dockdrag.h"
#include "frame.h"
#include "page.h"
#include "pane.h"
#include "titlebar.h"

#include <KColorScheme>
#include <KConfigGroup>
#include <KLocalizedString>
#include <KMessageBox>
#include <KSharedConfig>
#include <KWindowConfig>
#include <QAbstractButton>
#include <QAction>
#include <QActionGroup>
#include <QApplication>
#include <QCloseEvent>
#include <QColorDialog>
#include <QGridLayout>
#include <QMenu>
#include <QPainter>
#include <QPainterPath>
#include <QPixmap>
#include <QStackedWidget>
#include <QVBoxLayout>
#include <QWidgetAction>
#include <QWindow>

#include <algorithm>
#include <functional>

using namespace Qt::StringLiterals;

namespace
{
KConfigGroup sizes()
{
    return KSharedConfig::openStateConfig()->group(u"Window"_s);
}

struct ColorPreset {
    QColor color;
    QString name;
};

QList<ColorPreset> tabColorPresets()
{
    return {
        {QColor(0xC4, 0x2B, 0x1C), i18nc("@item:inmenu tab colour", "Red")},
        {QColor(0xCA, 0x50, 0x10), i18nc("@item:inmenu tab colour", "Orange")},
        {QColor(0xC1, 0x9C, 0x00), i18nc("@item:inmenu tab colour", "Yellow")},
        {QColor(0x10, 0x7C, 0x10), i18nc("@item:inmenu tab colour", "Green")},
        {QColor(0x00, 0x78, 0x78), i18nc("@item:inmenu tab colour", "Teal")},
        {QColor(0x00, 0x5F, 0xB8), i18nc("@item:inmenu tab colour", "Blue")},
        {QColor(0x4B, 0x4E, 0xAA), i18nc("@item:inmenu tab colour", "Indigo")},
        {QColor(0x8A, 0x3F, 0xB0), i18nc("@item:inmenu tab colour", "Purple")},
        {QColor(0xC2, 0x39, 0xB3), i18nc("@item:inmenu tab colour", "Pink")},
        {QColor(0x5C, 0x64, 0x70), i18nc("@item:inmenu tab colour", "Slate")},
    };
}

class SwatchButton : public QAbstractButton
{
public:
    SwatchButton(const QColor &color, const QString &name, bool selected, QWidget *parent)
        : QAbstractButton(parent)
        , m_color(color)
        , m_selected(selected)
    {
        setFixedSize(26, 26);
        setAttribute(Qt::WA_Hover);
        setToolTip(name);
        setAccessibleName(name);
        setCursor(Qt::PointingHandCursor);
    }

protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing);

        const QRectF outer = QRectF(rect()).adjusted(2, 2, -2, -2);
        if (underMouse() || m_selected) {
            QColor ring = palette().color(QPalette::Active, QPalette::WindowText);
            ring.setAlphaF(m_selected ? 0.85 : 0.4);
            painter.setPen(QPen(ring, 1.5));
            painter.setBrush(Qt::NoBrush);
            painter.drawEllipse(outer);
        }

        const QRectF disc = outer.adjusted(2.5, 2.5, -2.5, -2.5);
        painter.setPen(Qt::NoPen);
        painter.setBrush(m_color);
        painter.drawEllipse(disc);

        if (m_selected) {
            painter.setBrush(Pane::contrastingInk(m_color));
            painter.drawEllipse(disc.center(), 3.0, 3.0);
        }
    }

private:
    QColor m_color;
    bool m_selected;
};

QPixmap makePaneDragPreview(const Pane *pane, const QWidget *reference)
{
    constexpr int width = 200;
    constexpr int height = 34;
    const qreal dpr = reference->devicePixelRatioF();
    QPixmap pixmap(QSize(width, height) * dpr);
    pixmap.setDevicePixelRatio(dpr);
    pixmap.fill(Qt::transparent);

    QPainter painter(&pixmap);
    painter.setRenderHint(QPainter::Antialiasing);
    const QColor paneBg = pane->backgroundColor();
    QColor bg = paneBg.isValid() ? paneBg : KColorScheme(QPalette::Active, KColorScheme::View).background().color();
    bg.setAlphaF(0.92);
    const QColor ink = paneBg.isValid() ? Pane::contrastingInk(bg) : reference->palette().color(QPalette::Active, QPalette::WindowText);

    const QRectF box(1, 1, width - 2, height - 2);
    painter.setBrush(bg);
    painter.setPen(QPen(reference->palette().color(QPalette::Active, QPalette::Highlight), 1.5));
    painter.drawRoundedRect(box, 8, 8);

    QRect textRect = box.toRect().adjusted(10, 0, -10, 0);
    const QIcon icon = QIcon::fromTheme(u"utilities-terminal"_s);
    if (!icon.isNull()) {
        icon.paint(&painter, QRect(textRect.left(), textRect.center().y() - 8, 16, 16));
        textRect.setLeft(textRect.left() + 24);
    }
    painter.setPen(ink);
    painter.drawText(textRect,
                     Qt::AlignLeft | Qt::AlignVCenter | Qt::TextSingleLine,
                     painter.fontMetrics().elidedText(pane->title(), Qt::ElideRight, textRect.width()));
    painter.end();
    return pixmap;
}
}

Window::Window(const Command &command, QWidget *parent)
    : QWidget(parent)
    , m_menu(new QMenu(this))
    , m_bar(new TitleBar(m_menu, this))
    , m_pages(new QStackedWidget(this))
{
    init();
    addTab(command);
}

Window::Window(Page *page, QWidget *parent)
    : QWidget(parent)
    , m_menu(new QMenu(this))
    , m_bar(new TitleBar(m_menu, this))
    , m_pages(new QStackedWidget(this))
{
    init();
    if (page) {
        insertPage(0, page);
    }
}

Window::Window(Pane *pane, QWidget *parent)
    : QWidget(parent)
    , m_menu(new QMenu(this))
    , m_bar(new TitleBar(m_menu, this))
    , m_pages(new QStackedWidget(this))
{
    init();
    if (pane) {
        insertPage(0, new Page(pane, actions()));
    }
}

void Window::init()
{
    new Frame(this);
    setWindowIcon(QIcon::fromTheme(u"utilities-terminal"_s));
    auto *layout = new QVBoxLayout(this);
    layout->setSpacing(0);
    layout->addWidget(m_bar);
    layout->addWidget(m_pages, 1);
    makeActions();

    Tabs *tabs = m_bar->tabs();
    connect(m_bar, &TitleBar::newTabRequested, action(u"new-tab"_s), &QAction::trigger);
    connect(m_bar, &TitleBar::renameCommitted, this, [this](int index, const QString &name) {
        if (Page *p = page(index)) {
            p->setCustomTitle(name);
        }
    });
    connect(m_bar, &TitleBar::renameFinished, this, [this] {
        if (Page *p = current()) {
            p->setFocus();
        }
    });
    connect(tabs, &QTabBar::currentChanged, this, &Window::selectTab);
    connect(tabs, &QTabBar::tabCloseRequested, this, &Window::closeTab);
    connect(tabs, &QTabBar::tabMoved, this, [this](int from, int to) {
        QWidget *moved = m_pages->widget(from);
        m_pages->removeWidget(moved);
        m_pages->insertWidget(to, moved);
        m_pages->setCurrentIndex(m_bar->tabs()->currentIndex());
    });
    connect(tabs, &Tabs::menuRequested, this, &Window::showTabMenu);
    connect(tabs, &Tabs::renameRequested, this, &Window::beginRenameTab);
    connect(tabs, &Tabs::tabDragStarted, this, &Window::startTabDrag);
    connect(tabs, &Tabs::tabBarDropReceived, this, &Window::onTabBarDropReceived);

    connect(&DockDrag::instance(), &DockDrag::started, this, &Window::onDragStarted);
    connect(&DockDrag::instance(), &DockDrag::finished, this, &Window::onDragFinished);

    updateShape();
    // About 120 columns and 30 rows, as in Windows.
    resize(996, 600);
    create();
    KWindowConfig::restoreWindowSize(windowHandle(), sizes());
    resize(windowHandle()->size());
}

QList<Window *> Window::allWindows()
{
    QList<Window *> result;
    for (QWidget *widget : QApplication::topLevelWidgets()) {
        if (auto *win = qobject_cast<Window *>(widget); win && !win->testAttribute(Qt::WA_WState_Hidden)) {
            result.append(win);
        }
    }
    // Include hidden windows in tests (offscreen) if no visible windows exist, or include all living Window instances.
    if (result.isEmpty()) {
        for (QWidget *widget : QApplication::topLevelWidgets()) {
            if (auto *win = qobject_cast<Window *>(widget)) {
                result.append(win);
            }
        }
    }
    return result;
}

void Window::makeActions()
{
    const auto add = [this](const QString &name, const QString &icon, const QString &text, const QList<QKeySequence> &keys, const std::function<void()> &run) {
        auto *action = new QAction(QIcon::fromTheme(icon), text, this);
        action->setObjectName(name);
        action->setShortcuts(keys);
        connect(action, &QAction::triggered, this, run);
        addAction(action);
        return action;
    };
    const auto key = [](const char *keys) {
        return QKeySequence(QString::fromLatin1(keys), QKeySequence::PortableText);
    };
    const auto here = [this] {
        const Page *page = current();
        return page && page->current() ? page->current()->folder() : QString();
    };

    m_menu->addAction(add(u"new-tab"_s, u"tab-new"_s, i18nc("@action:inmenu", "New Tab"), {key("Ctrl+Shift+T")}, [this, here] {
        addTab({.folder = here(), .program = {}, .profile = {}, .colorScheme = {}});
    }));
    auto *profiles = new QMenu(i18nc("@title:menu", "New Tab with Profile"), this);
    connect(profiles, &QMenu::aboutToShow, this, [this, profiles] {
        fillProfiles(profiles);
    });
    m_menu->addMenu(profiles);
    m_menu->addAction(add(u"new-window"_s, u"window-new"_s, i18nc("@action:inmenu", "New Window"), {key("Ctrl+Shift+N")}, [here] {
        auto *win = new Window({.folder = here(), .program = {}, .profile = {}, .colorScheme = {}});
        win->setAttribute(Qt::WA_DeleteOnClose);
        win->show();
    }));
    m_menu->addSeparator();
    m_menu->addAction(
        add(u"split-right"_s, u"view-split-left-right"_s, i18nc("@action:inmenu", "Split Right"), {key("Alt+Shift++"), key("Alt+Shift+=")}, [this] {
            if (current()) {
                current()->split(Qt::Horizontal);
            }
        }));
    m_menu->addAction(add(u"split-down"_s, u"view-split-top-bottom"_s, i18nc("@action:inmenu", "Split Down"), {key("Alt+Shift+-"), key("Alt+Shift+_")}, [this] {
        if (current()) {
            current()->split(Qt::Vertical);
        }
    }));
    QAction *detachTab = add(u"move-pane-to-tab"_s, u"tab-detach"_s, i18nc("@action:inmenu", "Move Pane to New Tab"), {}, [this] {
        if (Page *p = current(); p && p->current()) {
            movePaneToNewTab(p, p->current());
        }
    });
    detachTab->setEnabled(false);
    m_menu->addAction(detachTab);
    QAction *detachWindow = add(u"move-pane-to-window"_s, u"window-new"_s, i18nc("@action:inmenu", "Move Pane to New Window"), {}, [this] {
        if (Page *p = current(); p && p->current()) {
            movePaneToNewWindow(p, p->current());
        }
    });
    detachWindow->setEnabled(false);
    m_menu->addAction(detachWindow);
    m_menu->addSeparator();

    auto *themeMenu = new QMenu(i18nc("@title:menu", "Theme"), this);
    themeMenu->setIcon(QIcon::fromTheme(u"preferences-desktop-color"_s));
    connect(themeMenu, &QMenu::aboutToShow, this, [this, themeMenu] {
        Page *p = current();
        if (!p) {
            return;
        }
        fillThemes(
            themeMenu,
            p->colorScheme(),
            [p](const QString &id) {
                p->setColorScheme(id);
            },
            [p] {
                p->resetTheme();
            });
    });
    m_menu->addMenu(themeMenu);
    m_menu->addSeparator();

    m_menu->addAction(add(u"find"_s, u"edit-find"_s, i18nc("@action:inmenu", "Find"), {key("Ctrl+Shift+F")}, [this] {
        if (current() && current()->current()) {
            current()->current()->find();
        }
    }));
    m_menu->addAction(add(u"full-screen"_s, u"view-fullscreen"_s, i18nc("@action:inmenu", "Full Screen"), {key("F11")}, [this] {
        setWindowState(windowState() ^ Qt::WindowFullScreen);
    }));
    m_menu->addSeparator();
    m_menu->addAction(add(u"settings"_s, u"configure"_s, i18nc("@action:inmenu", "Settings"), {key("Ctrl+,")}, [this] {
        if (current() && current()->current()) {
            current()->current()->showSettings();
        }
    }));

    add(u"close-pane"_s, u"tab-close"_s, i18nc("@action:inmenu", "Close Pane"), {key("Ctrl+Shift+W")}, [this] {
        if (Page *p = current(); p && p->current()) {
            closePane(p, p->current());
        }
    });
    const auto step = [this](int by) {
        if (count() > 0) {
            selectTab((m_pages->currentIndex() + by + count()) % count());
        }
    };
    add(u"next-tab"_s, {}, {}, {key("Ctrl+Tab"), key("Ctrl+PgDown")}, [step] {
        step(1);
    });
    add(u"previous-tab"_s, {}, {}, {key("Ctrl+Shift+Tab"), key("Ctrl+Shift+Backtab"), key("Ctrl+PgUp")}, [step] {
        step(-1);
    });
    for (int number = 1; number <= 9; ++number) {
        add(u"tab-%1"_s.arg(number), {}, {}, {QKeySequence(Qt::CTRL | Qt::ALT | Qt::Key(Qt::Key_0 + number))}, [this, number] {
            // The last one with 9, as in browsers.
            selectTab(number == 9 ? count() - 1 : number - 1);
        });
    }
    const std::pair<const char *, Qt::ArrowType> sides[] = {
        {"Alt+Left", Qt::LeftArrow},
        {"Alt+Right", Qt::RightArrow},
        {"Alt+Up", Qt::UpArrow},
        {"Alt+Down", Qt::DownArrow},
    };
    for (const auto &[keys, side] : sides) {
        QAction *action = add(u"focus-%1"_s.arg(int(side)), {}, {}, {key(keys)}, [this, side] {
            if (current()) {
                current()->moveFocus(side);
            }
        });
        // With a single terminal those keys belong to it.
        action->setEnabled(false);
    }
}

QMenu *Window::menu() const
{
    return m_menu;
}

QAction *Window::action(const QString &name) const
{
    return findChild<QAction *>(name, Qt::FindDirectChildrenOnly);
}

int Window::count() const
{
    return m_pages->count();
}

Page *Window::page(int index) const
{
    return qobject_cast<Page *>(m_pages->widget(index));
}

Page *Window::current() const
{
    return page(m_pages->currentIndex());
}

int Window::indexOf(const Page *page) const
{
    return m_pages->indexOf(const_cast<Page *>(page));
}

void Window::addTab(const Command &command)
{
    insertPage(count(), new Page(command, actions()));
}

void Window::insertPage(int index, Page *page)
{
    if (!page) {
        return;
    }
    index = std::clamp(index, 0, count());
    page->disconnect(this);
    page->setWindowActions(actions());

    connect(page, &Page::titleChanged, this, [this, page] {
        updateTitle(page);
    });
    connect(page, &Page::tabColorChanged, this, [this, page] {
        updateTabAppearance(page);
    });
    connect(page, &Page::themeChanged, this, [this, page] {
        updateTabAppearance(page);
    });
    connect(page, &Page::layoutChanged, this, [this] {
        updatePaneActions();
    });
    connect(page, &Page::paneDetachToTabRequested, this, [this, page](Pane *pane) {
        movePaneToNewTab(page, pane);
    });
    connect(page, &Page::paneDetachToWindowRequested, this, [this, page](Pane *pane) {
        movePaneToNewWindow(page, pane);
    });
    connect(page, &Page::paneCloseRequested, this, [this, page](Pane *pane) {
        closePane(page, pane);
    });
    connect(page, &Page::paneMenuRequested, this, [this, page](Pane *pane, const QPoint &pos) {
        showPaneMenu(page, pane, pos);
    });
    connect(page, &Page::paneDragRequested, this, [this, page](Pane *pane, const QPoint &hotSpot) {
        startPaneDrag(page, pane, hotSpot);
    });
    connect(page, &Page::dropReceived, this, [this, page](Pane *targetPane, Qt::Edge side) {
        onPageDropReceived(page, targetPane, side);
    });
    connect(page, &Page::finished, this, [this, page] {
        const int at = indexOf(page);
        if (at < 0) {
            return;
        }
        m_bar->cancelRename();
        m_pages->removeWidget(page);
        page->deleteLater();
        m_bar->tabs()->removeTab(at);
        if (count() == 0) {
            close();
        } else {
            selectTab(m_bar->tabs()->currentIndex());
            updatePaneActions();
        }
    });

    m_pages->insertWidget(index, page);
    m_bar->tabs()->insertTab(index, QIcon::fromTheme(u"utilities-terminal"_s), page->title());
    updateTitle(page);
    updateTabAppearance(page);
    selectTab(index);
    updatePaneActions();
}

Page *Window::takePage(Page *page)
{
    const int index = indexOf(page);
    if (index < 0) {
        return nullptr;
    }
    m_bar->cancelRename();
    page->disconnect(this);
    page->setDropOverlayEnabled(false);
    m_pages->removeWidget(page);
    page->setParent(nullptr);
    m_bar->tabs()->removeTab(index);
    if (count() == 0) {
        close();
    } else {
        selectTab(m_bar->tabs()->currentIndex());
        updatePaneActions();
    }
    return page;
}

void Window::selectTab(int index)
{
    if (index < 0 || index >= count()) {
        return;
    }
    if (index != m_bar->tabs()->currentIndex()) {
        m_bar->tabs()->setCurrentIndex(index); // it comes back here
        return;
    }
    m_pages->setCurrentIndex(index);
    updateTitle(page(index));
    updateTabAppearance(page(index));
    updatePaneActions();
    if (DockDrag::instance().isActive()) {
        updateDropOverlay();
    } else {
        page(index)->setFocus();
    }
}

void Window::beginRenameTab(int index)
{
    Page *target = page(index);
    if (!target) {
        return;
    }
    m_bar->beginRename(index, target->customTitle().isEmpty() ? target->title() : target->customTitle(), target->autoTitle());
}

void Window::updateTitle(const Page *page)
{
    const int index = indexOf(page);
    if (index < 0) {
        return;
    }
    // An “&” in it is not a shortcut.
    m_bar->tabs()->setTabText(index, QString(page->title()).replace(u'&', "&&"_L1));
    QString tip = page->title();
    if (!page->customTitle().isEmpty() && !page->autoTitle().isEmpty() && page->customTitle() != page->autoTitle()) {
        tip = page->customTitle() + u'\n' + page->autoTitle();
    }
    m_bar->tabs()->setTabToolTip(index, tip);
    if (index == m_pages->currentIndex()) {
        setWindowTitle(page->title());
        updatePaneActions();
    }
}

void Window::updateTabAppearance(const Page *page)
{
    const int index = indexOf(page);
    if (index < 0) {
        return;
    }
    m_bar->tabs()->setTabColor(index, page->tabColor());
    m_bar->tabs()->setTabSurfaceColor(index, page->backgroundColor());
    if (index == m_pages->currentIndex()) {
        update();
    }
}

void Window::updatePaneActions()
{
    const Page *cur = current();
    const bool severalPanes = cur && cur->panes().size() > 1;
    const bool canDetachWindow = severalPanes || count() > 1;
    for (const Qt::ArrowType side : {Qt::LeftArrow, Qt::RightArrow, Qt::UpArrow, Qt::DownArrow}) {
        if (QAction *a = action(u"focus-%1"_s.arg(int(side)))) {
            a->setEnabled(severalPanes);
        }
    }
    if (QAction *a = action(u"move-pane-to-tab"_s)) {
        a->setEnabled(severalPanes);
    }
    if (QAction *a = action(u"move-pane-to-window"_s)) {
        a->setEnabled(canDetachWindow);
    }
    const bool multipleTabs = count() > 1;
    for (int i = 0; i < count(); ++i) {
        if (Page *p = page(i)) {
            p->updateCanDetach(multipleTabs);
        }
    }
}

void Window::closePane(Page *page, Pane *pane)
{
    if (!page || !pane) {
        return;
    }
    if (page->panes().size() == 1) {
        closeTab(indexOf(page));
        return;
    }
    if (const QString program = pane->runningProgram(); program.isEmpty()
        || KMessageBox::warningContinueCancel(this,
                                              i18nc("@info %1 is a program", "“%1” is still running, and will be closed.", program),
                                              i18nc("@title:window", "Close Pane?"),
                                              KStandardGuiItem::close())
            == KMessageBox::Continue) {
        page->closePane(pane);
    }
}

Window *Window::movePageToNewWindow(Page *page)
{
    if (!page || count() <= 1 || indexOf(page) < 0) {
        return nullptr;
    }
    Page *taken = takePage(page);
    if (!taken) {
        return nullptr;
    }
    auto *win = new Window(taken);
    win->setAttribute(Qt::WA_DeleteOnClose);
    win->show();
    return win;
}

Page *Window::movePaneToNewTab(Page *sourcePage, Pane *pane, int insertIndex)
{
    if (!sourcePage || !pane || sourcePage->panes().size() <= 1 || indexOf(sourcePage) < 0) {
        return nullptr;
    }
    Pane *taken = sourcePage->takePane(pane);
    if (!taken) {
        return nullptr;
    }
    const int at = insertIndex >= 0 ? insertIndex : indexOf(sourcePage) + 1;
    auto *newPage = new Page(taken, actions());
    insertPage(at, newPage);
    return newPage;
}

Window *Window::movePaneToNewWindow(Page *sourcePage, Pane *pane)
{
    if (!sourcePage || !pane || indexOf(sourcePage) < 0) {
        return nullptr;
    }
    if (sourcePage->panes().size() <= 1) {
        return movePageToNewWindow(sourcePage);
    }
    Pane *taken = sourcePage->takePane(pane);
    if (!taken) {
        return nullptr;
    }
    auto *win = new Window(taken);
    win->setAttribute(Qt::WA_DeleteOnClose);
    win->show();
    return win;
}

bool Window::mergePageInto(Window *sourceWindow, Page *sourcePage, Window *targetWindow, Page *targetPage, Pane *targetPane, Qt::Edge side)
{
    if (!sourceWindow || !sourcePage || !targetWindow || !targetPage || sourcePage == targetPage) {
        return false;
    }
    if (!targetPane) {
        targetPane = targetPage->current();
    }
    if (!targetPane) {
        return false;
    }
    QPointer<Window> target(targetWindow);
    QWidget *content = sourcePage->takeContent();
    if (!content) {
        return false;
    }
    sourceWindow->takePage(sourcePage);
    sourcePage->deleteLater();
    targetPage->insertContent(content, targetPane, side);
    if (target) {
        target->selectTab(target->indexOf(targetPage));
        target->raise();
        target->activateWindow();
    }
    return true;
}

bool Window::movePaneInto(Window *sourceWindow, Page *sourcePage, Pane *pane, Window *targetWindow, Page *targetPage, Pane *targetPane, Qt::Edge side)
{
    if (!sourceWindow || !sourcePage || !pane || !targetWindow || !targetPage) {
        return false;
    }
    if (!targetPane) {
        targetPane = targetPage->current();
    }
    if (!targetPane || pane == targetPane) {
        return false;
    }
    if (sourcePage == targetPage && sourcePage->panes().size() <= 1) {
        return false;
    }
    QPointer<Window> target(targetWindow);
    Pane *taken = sourcePage->takePane(pane);
    if (!taken) {
        return false;
    }
    if (sourcePage->panes().isEmpty()) {
        sourceWindow->takePage(sourcePage);
        sourcePage->deleteLater();
    }
    targetPage->insertContent(taken, targetPane, side);
    if (target) {
        target->selectTab(target->indexOf(targetPage));
        target->raise();
        target->activateWindow();
    }
    return true;
}

bool Window::movePageToWindow(Window *sourceWindow, Page *sourcePage, Window *targetWindow, int insertIndex)
{
    if (!sourceWindow || !sourcePage || !targetWindow) {
        return false;
    }
    if (sourceWindow == targetWindow) {
        const int from = sourceWindow->indexOf(sourcePage);
        if (from < 0) {
            return false;
        }
        int to = insertIndex > from ? insertIndex - 1 : insertIndex;
        to = std::clamp(to, 0, sourceWindow->count() - 1);
        if (from != to) {
            sourceWindow->m_bar->tabs()->moveTab(from, to);
        }
        sourceWindow->selectTab(sourceWindow->indexOf(sourcePage));
        return true;
    }
    QPointer<Window> target(targetWindow);
    Page *taken = sourceWindow->takePage(sourcePage);
    if (!taken) {
        return false;
    }
    if (target) {
        target->insertPage(insertIndex, taken);
        target->raise();
        target->activateWindow();
    }
    return true;
}

Page *Window::movePaneToWindowTab(Window *sourceWindow, Page *sourcePage, Pane *pane, Window *targetWindow, int insertIndex)
{
    if (!sourceWindow || !sourcePage || !pane || !targetWindow) {
        return nullptr;
    }
    if (sourcePage->panes().size() <= 1) {
        return movePageToWindow(sourceWindow, sourcePage, targetWindow, insertIndex) ? sourcePage : nullptr;
    }
    Pane *taken = sourcePage->takePane(pane);
    if (!taken) {
        return nullptr;
    }
    auto *newPage = new Page(taken, targetWindow->actions());
    targetWindow->insertPage(insertIndex, newPage);
    targetWindow->raise();
    targetWindow->activateWindow();
    return newPage;
}

void Window::fillProfiles(QMenu *menu)
{
    menu->clear();
    if (!current() || !current()->current()) {
        return;
    }
    const Pane *pane = current()->current();
    const QString folder = pane->folder();
    QStringList names = pane->profiles();
    names.sort(Qt::CaseInsensitive);
    for (const QString &name : std::as_const(names)) {
        menu->addAction(QString(name).replace(u'&', "&&"_L1), this, [this, name, folder] {
            addTab({.folder = folder, .program = {}, .profile = name, .colorScheme = {}});
        });
    }
}

void Window::fillThemes(QMenu *menu, const QString &activeScheme, const std::function<void(const QString &)> &apply, const std::function<void()> &reset)
{
    menu->clear();
    auto *group = new QActionGroup(menu);
    group->setExclusive(true);

    QAction *systemAction = menu->addAction(i18nc("@action:inmenu", "System Theme"), this, reset);
    systemAction->setCheckable(true);
    systemAction->setChecked(activeScheme.isEmpty());
    group->addAction(systemAction);

    const QList<ColorScheme> schemes = Pane::colorSchemes();
    if (!schemes.isEmpty()) {
        menu->addSeparator();
    }
    for (const ColorScheme &scheme : schemes) {
        QAction *item = menu->addAction(Pane::colorSchemeIcon(scheme), QString(scheme.name).replace(u'&', "&&"_L1), this, [apply, id = scheme.id] {
            apply(id);
        });
        item->setCheckable(true);
        item->setChecked(!activeScheme.isEmpty() && activeScheme.compare(scheme.id, Qt::CaseInsensitive) == 0);
        group->addAction(item);
    }
}

void Window::fillColorMenu(QMenu *menu, Page *clicked)
{
    auto *swatches = new QWidget(menu);
    auto *grid = new QGridLayout(swatches);
    grid->setContentsMargins(10, 8, 10, 8);
    grid->setSpacing(6);

    const QColor currentColor = clicked->tabColor();
    const QList<ColorPreset> presets = tabColorPresets();
    for (int i = 0; i < presets.size(); ++i) {
        const ColorPreset &preset = presets[i];
        auto *button = new SwatchButton(preset.color, preset.name, currentColor == preset.color, swatches);
        connect(button, &QAbstractButton::clicked, this, [clicked, color = preset.color, menu] {
            clicked->setTabColor(color);
            if (QWidget *parentMenu = menu->parentWidget()) {
                parentMenu->close();
            }
            menu->close();
        });
        grid->addWidget(button, i / 5, i % 5);
    }
    auto *gridAction = new QWidgetAction(menu);
    gridAction->setDefaultWidget(swatches);
    menu->addAction(gridAction);

    menu->addSeparator();
    menu->addAction(QIcon::fromTheme(u"color-picker"_s), i18nc("@action:inmenu", "Custom Color…"), this, [this, clicked] {
        const QColor initial = clicked->tabColor().isValid() ? clicked->tabColor() : palette().color(QPalette::Active, QPalette::Highlight);
        const QColor chosen = QColorDialog::getColor(initial, this, i18nc("@title:window", "Tab Color"));
        if (chosen.isValid()) {
            clicked->setTabColor(chosen);
        }
    });
    QAction *reset = menu->addAction(QIcon::fromTheme(u"edit-clear"_s), i18nc("@action:inmenu", "Reset Color"), this, [clicked] {
        clicked->setTabColor({});
    });
    reset->setEnabled(currentColor.isValid());
}

void Window::fillMergeMenu(QMenu *menu, Page *sourcePage)
{
    const std::pair<QString, Qt::Edge> directions[] = {
        {i18nc("@action:inmenu", "Split Right"), Qt::RightEdge},
        {i18nc("@action:inmenu", "Split Down"), Qt::BottomEdge},
        {i18nc("@action:inmenu", "Split Left"), Qt::LeftEdge},
        {i18nc("@action:inmenu", "Split Up"), Qt::TopEdge},
    };
    const auto addTarget = [this, menu, sourcePage, &directions](Window *targetWin, Page *targetPage) {
        QMenu *sub = menu->addMenu(QIcon::fromTheme(u"utilities-terminal"_s), QString(targetPage->title()).replace(u'&', "&&"_L1));
        for (const auto &[label, edge] : directions) {
            const QString icon = (edge == Qt::LeftEdge || edge == Qt::RightEdge) ? u"view-split-left-right"_s : u"view-split-top-bottom"_s;
            sub->addAction(QIcon::fromTheme(icon), label, this, [this, sourcePage, targetWin, targetPage, edge] {
                mergePageInto(this, sourcePage, targetWin, targetPage, targetPage->current(), edge);
            });
        }
    };

    bool any = false;
    for (int i = 0; i < count(); ++i) {
        if (Page *targetPage = page(i); targetPage && targetPage != sourcePage) {
            addTarget(this, targetPage);
            any = true;
        }
    }
    const QList<Window *> windows = allWindows();
    bool addedSeparator = false;
    for (Window *other : windows) {
        if (!other || other == this) {
            continue;
        }
        for (int i = 0; i < other->count(); ++i) {
            if (Page *targetPage = other->page(i)) {
                if (any && !addedSeparator) {
                    menu->addSeparator();
                    addedSeparator = true;
                }
                addTarget(other, targetPage);
                any = true;
            }
        }
    }
    menu->setEnabled(any);
}

void Window::showTabMenu(int index, const QPoint &position)
{
    Page *clicked = page(index);
    if (!clicked) {
        return;
    }
    QMenu menu(this);
    menu.addAction(QIcon::fromTheme(u"edit-rename"_s), i18nc("@action:inmenu", "Rename Tab…"), this, [this, clicked] {
        // Queue until the popup menu has closed so it cannot steal focus back from the inline editor.
        QMetaObject::invokeMethod(
            this,
            [this, target = QPointer<Page>(clicked)] {
                if (target) {
                    beginRenameTab(indexOf(target));
                }
            },
            Qt::QueuedConnection);
    });

    QMenu *colorMenu = menu.addMenu(QIcon::fromTheme(u"fill-color"_s), i18nc("@title:menu", "Tab Color"));
    fillColorMenu(colorMenu, clicked);

    QMenu *themeMenu = menu.addMenu(QIcon::fromTheme(u"preferences-desktop-color"_s), i18nc("@title:menu", "Theme"));
    fillThemes(
        themeMenu,
        clicked->colorScheme(),
        [clicked](const QString &id) {
            clicked->setColorScheme(id);
        },
        [clicked] {
            clicked->resetTheme();
        });

    menu.addSeparator();
    QMenu *mergeMenu = menu.addMenu(QIcon::fromTheme(u"view-split-left-right"_s), i18nc("@title:menu", "Split into Tab"));
    fillMergeMenu(mergeMenu, clicked);

    QAction *toWindow = menu.addAction(QIcon::fromTheme(u"window-new"_s), i18nc("@action:inmenu", "Move to New Window"), this, [this, clicked] {
        movePageToNewWindow(clicked);
    });
    toWindow->setEnabled(count() > 1);

    menu.addSeparator();
    menu.addAction(QIcon::fromTheme(u"tab-duplicate"_s), i18nc("@action:inmenu", "Duplicate Tab"), this, [this, clicked] {
        const Pane *pane = clicked->current();
        addTab({
            .folder = pane ? pane->folder() : QString(),
            .program = {},
            .profile = (pane && !pane->followsTheme()) ? pane->profile() : QString(),
            .colorScheme = pane ? pane->colorScheme() : QString(),
        });
    });
    menu.addAction(QIcon::fromTheme(u"tab-close"_s), i18nc("@action:inmenu", "Close Tab"), this, [this, index] {
        closeTab(index);
    });
    QAction *others = menu.addAction(QIcon::fromTheme(u"tab-close-other"_s), i18nc("@action:inmenu", "Close Other Tabs"), this, [this, clicked] {
        QList<Page *> rest;
        for (int i = 0; i < count(); ++i) {
            if (page(i) != clicked) {
                rest.append(page(i));
            }
        }
        if (mayClose(rest, i18nc("@title:window", "Close Other Tabs?"), i18nc("@action:button", "Close Tabs"))) {
            for (Page *page : std::as_const(rest)) {
                Q_EMIT page->finished();
            }
        }
    });
    others->setEnabled(count() > 1);
    menu.exec(position);
}

void Window::showPaneMenu(Page *page, Pane *pane, const QPoint &position)
{
    if (!page || !pane) {
        return;
    }
    QMenu menu(this);
    menu.addAction(QIcon::fromTheme(u"view-split-left-right"_s), i18nc("@action:inmenu", "Split Right"), this, [page, pane] {
        page->splitPane(pane, Qt::Horizontal);
    });
    menu.addAction(QIcon::fromTheme(u"view-split-top-bottom"_s), i18nc("@action:inmenu", "Split Down"), this, [page, pane] {
        page->splitPane(pane, Qt::Vertical);
    });
    menu.addSeparator();

    QMenu *themeMenu = menu.addMenu(QIcon::fromTheme(u"preferences-desktop-color"_s), i18nc("@title:menu", "Theme"));
    fillThemes(
        themeMenu,
        pane->colorScheme(),
        [pane](const QString &id) {
            pane->setColorScheme(id);
        },
        [pane] {
            pane->resetTheme();
        });
    menu.addSeparator();

    QAction *toTab = menu.addAction(QIcon::fromTheme(u"tab-detach"_s), i18nc("@action:inmenu", "Move Pane to New Tab"), this, [this, page, pane] {
        movePaneToNewTab(page, pane);
    });
    toTab->setEnabled(page->panes().size() > 1);

    QAction *toWindow = menu.addAction(QIcon::fromTheme(u"window-new"_s), i18nc("@action:inmenu", "Move Pane to New Window"), this, [this, page, pane] {
        movePaneToNewWindow(page, pane);
    });
    toWindow->setEnabled(page->panes().size() > 1 || count() > 1);

    menu.addSeparator();
    menu.addAction(QIcon::fromTheme(u"tab-close"_s), i18nc("@action:inmenu", "Close Pane"), this, [this, page, pane] {
        closePane(page, pane);
    });
    menu.exec(position);
}

void Window::startTabDrag(int index, int previousIndex, const QPoint &hotSpot)
{
    Page *dragged = page(index);
    if (!dragged) {
        return;
    }
    if (previousIndex >= 0 && previousIndex != index && previousIndex < count()) {
        m_dragFallbackPage = page(previousIndex);
    } else if (index > 0) {
        m_dragFallbackPage = page(index - 1);
    } else if (index + 1 < count()) {
        m_dragFallbackPage = page(index + 1);
    } else {
        m_dragFallbackPage = nullptr;
    }

    const QPixmap preview = m_bar->tabs()->makeDragPreview(index);
    QPointer<Page> draggedGuard(dragged);
    const DockDrag::Outcome outcome = DockDrag::instance().run(this, {this, dragged, nullptr}, preview, hotSpot);
    m_dragFallbackPage = nullptr;

    if (outcome == DockDrag::Outcome::DetachedOutside && draggedGuard && count() > 1) {
        movePageToNewWindow(draggedGuard);
    } else if (outcome == DockDrag::Outcome::Cancelled && draggedGuard) {
        if (const int idx = indexOf(draggedGuard); idx >= 0) {
            selectTab(idx);
        }
    }
}

void Window::startPaneDrag(Page *sourcePage, Pane *pane, const QPoint &hotSpot)
{
    if (!sourcePage || !pane) {
        return;
    }
    const QPixmap preview = makePaneDragPreview(pane, this);
    const QPoint clampedHotSpot(std::clamp(hotSpot.x(), 12, std::max(12, preview.width() / int(preview.devicePixelRatio()) - 12)), 17);
    QPointer<Page> pageGuard(sourcePage);
    QPointer<Pane> paneGuard(pane);
    const DockDrag::Outcome outcome = DockDrag::instance().run(this, {this, sourcePage, pane}, preview, clampedHotSpot);
    if (outcome == DockDrag::Outcome::DetachedOutside && pageGuard && paneGuard) {
        movePaneToNewWindow(pageGuard, paneGuard);
    }
}

void Window::onDragStarted()
{
    const DragPayload &payload = DockDrag::instance().payload();
    if (!payload.sourcePane && payload.sourceWindow == this && current() == payload.sourcePage && m_dragFallbackPage) {
        if (const int fallback = indexOf(m_dragFallbackPage); fallback >= 0) {
            selectTab(fallback);
        }
    }
    updateDropOverlay();
}

void Window::onDragFinished()
{
    for (int i = 0; i < count(); ++i) {
        if (Page *p = page(i)) {
            p->setDropOverlayEnabled(false);
        }
    }
    m_bar->tabs()->clearDropIndicator();
}

void Window::updateDropOverlay()
{
    const DragPayload &payload = DockDrag::instance().payload();
    Page *cur = current();
    for (int i = 0; i < count(); ++i) {
        Page *p = page(i);
        if (!p) {
            continue;
        }
        const bool sameTabSelf = !payload.sourcePane && payload.sourcePage == p;
        p->setDropOverlayEnabled(p == cur && !sameTabSelf);
    }
}

void Window::onPageDropReceived(Page *targetPage, Pane *targetPane, Qt::Edge side)
{
    const DragPayload payload = DockDrag::instance().payload();
    if (!payload.sourceWindow || !payload.sourcePage) {
        return;
    }
    if (payload.sourcePane) {
        movePaneInto(payload.sourceWindow, payload.sourcePage, payload.sourcePane, this, targetPage, targetPane, side);
    } else {
        mergePageInto(payload.sourceWindow, payload.sourcePage, this, targetPage, targetPane, side);
    }
}

void Window::onTabBarDropReceived(int insertIndex)
{
    const DragPayload payload = DockDrag::instance().payload();
    if (!payload.sourceWindow || !payload.sourcePage) {
        return;
    }
    if (payload.sourcePane) {
        movePaneToWindowTab(payload.sourceWindow, payload.sourcePage, payload.sourcePane, this, insertIndex);
    } else {
        movePageToWindow(payload.sourceWindow, payload.sourcePage, this, insertIndex);
    }
}

bool Window::mayClose(const QList<Page *> &pages, const QString &question, const QString &button)
{
    QStringList programs;
    for (const Page *page : pages) {
        for (const Pane *pane : page->panes()) {
            if (const QString program = pane->runningProgram(); !program.isEmpty()) {
                programs.append(program);
            }
        }
    }
    if (programs.isEmpty()) {
        return true;
    }
    programs.removeDuplicates();
    return KMessageBox::warningContinueCancelList(this,
                                                  i18nc("@info", "These programs are still running, and will be closed:"),
                                                  programs,
                                                  question,
                                                  KGuiItem(button, u"tab-close"_s))
        == KMessageBox::Continue;
}

bool Window::closeTab(int index)
{
    Page *closed = page(index);
    if (!closed || !mayClose({closed}, i18nc("@title:window", "Close Tab?"), i18nc("@action:button", "Close Tab"))) {
        return false;
    }
    Q_EMIT closed->finished();
    return true;
}

void Window::closeEvent(QCloseEvent *event)
{
    QList<Page *> all;
    for (int i = 0; i < count(); ++i) {
        all.append(page(i));
    }
    if (!mayClose(all, i18nc("@title:window", "Close Window?"), i18nc("@action:button", "Close Window"))) {
        event->ignore();
        return;
    }
    KConfigGroup group = sizes();
    KWindowConfig::saveWindowSize(windowHandle(), group);
    group.syncNow();
    QWidget::closeEvent(event);
}

void Window::changeEvent(QEvent *event)
{
    if (event->type() == QEvent::WindowStateChange) {
        m_bar->setVisible(!isFullScreen());
        updateShape();
    }
    if (event->type() == QEvent::ActivationChange) {
        m_bar->update();
    }
    QWidget::changeEvent(event);
}

void Window::resizeEvent(QResizeEvent *event)
{
    QWidget::resizeEvent(event);
    updateShape();
}

void Window::updateShape()
{
    const int radius = int(Frame::radius(this));
    const int line = radius ? 1 : 0;
    layout()->setContentsMargins(line, line, line, line);
    layout()->activate();
    if (!radius) {
        m_pages->clearMask();
        return;
    }
    // The terminals paint everything they have: they are cut like the window. Its background, which is of the same colour,
    // smooths the corner.
    QPainterPath shape;
    shape.addRoundedRect(QRectF(0, -2 * radius, m_pages->width(), m_pages->height() + 2 * radius), radius - 1, radius - 1);
    m_pages->setMask(QRegion(shape.toFillPolygon().toPolygon()));
}

void Window::paintEvent(QPaintEvent *)
{
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing);
    const qreal radius = Frame::radius(this);
    const qreal half = radius > 0 ? 0.5 : 0;
    QPainterPath shape;
    shape.addRoundedRect(QRectF(rect()).adjusted(half, half, -half, -half), radius, radius);
    // Darker than the bar of other windows, in light and in dark, so that the open tab stands out.
    painter.fillPath(shape, KColorScheme(QPalette::Active, KColorScheme::Window).background(KColorScheme::AlternateBackground));
    painter.save();
    painter.setClipPath(shape);
    const QColor paneBg = current() ? current()->backgroundColor() : QColor();
    painter.fillRect(m_pages->geometry(), paneBg.isValid() ? QBrush(paneBg) : KColorScheme(QPalette::Active, KColorScheme::View).background());
    painter.restore();
    if (radius > 0) {
        QColor line = palette().color(QPalette::Active, QPalette::WindowText);
        line.setAlphaF(isActiveWindow() ? 0.2 : 0.12);
        painter.setPen(line);
        painter.drawPath(shape);
    }
}
