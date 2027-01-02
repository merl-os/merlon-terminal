#pragma once

#include "command.h"

#include <QPointer>
#include <QWidget>

class Page;
class Pane;
class QAction;
class QMenu;
class QStackedWidget;
class TitleBar;

class Window : public QWidget
{
    Q_OBJECT
public:
    explicit Window(const Command &command, QWidget *parent = nullptr);
    explicit Window(Page *page, QWidget *parent = nullptr);
    explicit Window(Pane *pane, QWidget *parent = nullptr);

    static QList<Window *> allWindows();

    int count() const;
    Page *page(int index) const;
    Page *current() const;
    int indexOf(const Page *page) const;

    void addTab(const Command &command);
    void insertPage(int index, Page *page);
    Page *takePage(Page *page);
    /** Asks first if a program would be lost. */
    bool closeTab(int index);
    void selectTab(int index);
    void beginRenameTab(int index);

    Window *movePageToNewWindow(Page *page);
    Page *movePaneToNewTab(Page *sourcePage, Pane *pane, int insertIndex = -1);
    Window *movePaneToNewWindow(Page *sourcePage, Pane *pane);

    static bool mergePageInto(Window *sourceWindow, Page *sourcePage, Window *targetWindow, Page *targetPage, Pane *targetPane, Qt::Edge side);
    static bool movePaneInto(Window *sourceWindow, Page *sourcePage, Pane *pane, Window *targetWindow, Page *targetPage, Pane *targetPane, Qt::Edge side);
    static bool movePageToWindow(Window *sourceWindow, Page *sourcePage, Window *targetWindow, int insertIndex);
    static Page *movePaneToWindowTab(Window *sourceWindow, Page *sourcePage, Pane *pane, Window *targetWindow, int insertIndex);

    QMenu *menu() const;
    QAction *action(const QString &name) const;

protected:
    void closeEvent(QCloseEvent *event) override;
    void paintEvent(QPaintEvent *event) override;
    void resizeEvent(QResizeEvent *event) override;
    void changeEvent(QEvent *event) override;

private:
    void init();
    void makeActions();
    void showTabMenu(int index, const QPoint &position);
    void showPaneMenu(Page *page, Pane *pane, const QPoint &position);
    void fillProfiles(QMenu *menu);
    void fillThemes(QMenu *menu, const QString &activeScheme, const std::function<void(const QString &)> &apply, const std::function<void()> &reset);
    void fillColorMenu(QMenu *menu, Page *page);
    void fillMergeMenu(QMenu *menu, Page *sourcePage);
    void closePane(Page *page, Pane *pane);
    void updateTitle(const Page *page);
    void updateTabAppearance(const Page *page);
    void updatePaneActions();
    void updateShape();
    bool mayClose(const QList<Page *> &pages, const QString &question, const QString &button);
    void startTabDrag(int index, int previousIndex, const QPoint &hotSpot);
    void startPaneDrag(Page *sourcePage, Pane *pane, const QPoint &hotSpot);
    void onDragStarted();
    void onDragFinished();
    void onPageDropReceived(Page *targetPage, Pane *targetPane, Qt::Edge side);
    void onTabBarDropReceived(int insertIndex);
    void updateDropOverlay();

    QMenu *m_menu;
    TitleBar *m_bar;
    QStackedWidget *m_pages;
    QPointer<Page> m_dragFallbackPage;
};
