#include "window.h"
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
#include <QAction>
#include <QCloseEvent>
#include <QCoreApplication>
#include <QMenu>
#include <QPainter>
#include <QPainterPath>
#include <QProcess>
#include <QStackedWidget>
#include <QVBoxLayout>
#include <QWindow>

using namespace Qt::StringLiterals;

namespace
{
KConfigGroup sizes()
{
    return KSharedConfig::openStateConfig()->group(u"Window"_s);
}
}

Window::Window(const Command &command, QWidget *parent)
    : QWidget(parent)
    , m_menu(new QMenu(this))
    , m_bar(new TitleBar(m_menu, this))
    , m_pages(new QStackedWidget(this))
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
    connect(tabs, &QTabBar::currentChanged, this, &Window::selectTab);
    connect(tabs, &QTabBar::tabCloseRequested, this, &Window::closeTab);
    connect(tabs, &QTabBar::tabMoved, this, [this](int from, int to) {
        QWidget *moved = m_pages->widget(from);
        m_pages->removeWidget(moved);
        m_pages->insertWidget(to, moved);
        m_pages->setCurrentIndex(m_bar->tabs()->currentIndex());
    });
    connect(tabs, &Tabs::menuRequested, this, &Window::showTabMenu);

    addTab(command);
    updateShape();
    // About 120 columns and 30 rows, as in Windows.
    resize(996, 600);
    create();
    KWindowConfig::restoreWindowSize(windowHandle(), sizes());
    resize(windowHandle()->size());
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
        addTab({.folder = here(), .program = {}, .profile = {}});
    }));
    auto *profiles = new QMenu(i18nc("@title:menu", "New Tab with Profile"), this);
    connect(profiles, &QMenu::aboutToShow, this, [this, profiles] {
        fillProfiles(profiles);
    });
    m_menu->addMenu(profiles);
    m_menu->addAction(add(u"new-window"_s, u"window-new"_s, i18nc("@action:inmenu", "New Window"), {key("Ctrl+Shift+N")}, [here] {
        QProcess::startDetached(QCoreApplication::applicationFilePath(), {u"--workdir"_s, here()});
    }));
    m_menu->addSeparator();
    m_menu->addAction(
        add(u"split-right"_s, u"view-split-left-right"_s, i18nc("@action:inmenu", "Split Right"), {key("Alt+Shift++"), key("Alt+Shift+=")}, [this] {
            current()->split(Qt::Horizontal);
        }));
    m_menu->addAction(add(u"split-down"_s, u"view-split-top-bottom"_s, i18nc("@action:inmenu", "Split Down"), {key("Alt+Shift+-"), key("Alt+Shift+_")}, [this] {
        current()->split(Qt::Vertical);
    }));
    m_menu->addSeparator();
    m_menu->addAction(add(u"find"_s, u"edit-find"_s, i18nc("@action:inmenu", "Find"), {key("Ctrl+Shift+F")}, [this] {
        current()->current()->find();
    }));
    m_menu->addAction(add(u"full-screen"_s, u"view-fullscreen"_s, i18nc("@action:inmenu", "Full Screen"), {key("F11")}, [this] {
        setWindowState(windowState() ^ Qt::WindowFullScreen);
    }));
    m_menu->addSeparator();
    m_menu->addAction(add(u"settings"_s, u"configure"_s, i18nc("@action:inmenu", "Settings"), {key("Ctrl+,")}, [this] {
        current()->current()->showSettings();
    }));

    add(u"close-pane"_s, u"tab-close"_s, i18nc("@action:inmenu", "Close Pane"), {key("Ctrl+Shift+W")}, [this] {
        Page *page = current();
        if (page->panes().size() == 1) {
            closeTab(m_pages->currentIndex());
        } else if (const QString program = page->current()->runningProgram(); program.isEmpty()
                   || KMessageBox::warningContinueCancel(this,
                                                         i18nc("@info %1 is a program", "“%1” is still running, and will be closed.", program),
                                                         i18nc("@title:window", "Close Pane?"),
                                                         KStandardGuiItem::close())
                       == KMessageBox::Continue) {
            page->closeCurrent();
        }
    });
    const auto step = [this](int by) {
        selectTab((m_pages->currentIndex() + by + count()) % count());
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
            current()->moveFocus(side);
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
    auto *page = new Page(command, actions());
    connect(page, &Page::titleChanged, this, [this, page] {
        updateTitle(page);
    });
    connect(page, &Page::finished, this, [this, page] {
        const int index = indexOf(page);
        m_pages->removeWidget(page);
        page->deleteLater();
        m_bar->tabs()->removeTab(index);
        if (count() == 0) {
            close();
        } else {
            selectTab(m_bar->tabs()->currentIndex());
        }
    });
    m_pages->addWidget(page);
    const int index = m_bar->tabs()->addTab(QIcon::fromTheme(u"utilities-terminal"_s), page->title());
    updateTitle(page);
    selectTab(index);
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
    page(index)->setFocus();
}

void Window::updateTitle(const Page *page)
{
    const int index = indexOf(page);
    if (index < 0) {
        return;
    }
    // An “&” in it is not a shortcut.
    m_bar->tabs()->setTabText(index, QString(page->title()).replace(u'&', "&&"_L1));
    m_bar->tabs()->setTabToolTip(index, page->title());
    if (index == m_pages->currentIndex()) {
        setWindowTitle(page->title());
        const bool several = page->panes().size() > 1;
        for (const Qt::ArrowType side : {Qt::LeftArrow, Qt::RightArrow, Qt::UpArrow, Qt::DownArrow}) {
            action(u"focus-%1"_s.arg(int(side)))->setEnabled(several);
        }
    }
}

void Window::fillProfiles(QMenu *menu)
{
    menu->clear();
    const Pane *pane = current()->current();
    const QString folder = pane->folder();
    QStringList names = pane->profiles();
    names.sort(Qt::CaseInsensitive);
    for (const QString &name : std::as_const(names)) {
        menu->addAction(QString(name).replace(u'&', "&&"_L1), this, [this, name, folder] {
            addTab({.folder = folder, .program = {}, .profile = name});
        });
    }
}

void Window::showTabMenu(int index, const QPoint &position)
{
    QMenu menu(this);
    const Page *clicked = page(index);
    menu.addAction(QIcon::fromTheme(u"tab-duplicate"_s), i18nc("@action:inmenu", "Duplicate Tab"), this, [this, clicked] {
        addTab({.folder = clicked->current()->folder(), .program = {}, .profile = {}});
    });
    menu.addSeparator();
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
    painter.fillRect(m_pages->geometry(), KColorScheme(QPalette::Active, KColorScheme::View).background());
    painter.restore();
    if (radius > 0) {
        QColor line = palette().color(QPalette::Active, QPalette::WindowText);
        line.setAlphaF(isActiveWindow() ? 0.2 : 0.12);
        painter.setPen(line);
        painter.drawPath(shape);
    }
}
