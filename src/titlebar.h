#pragma once

#include <QAbstractButton>
#include <QColor>
#include <QTabBar>
#include <QToolButton>

class QLineEdit;
class QTimer;

/** Minimize, maximize and close, like those of the Merlon decoration. */
class CaptionButton : public QAbstractButton
{
    Q_OBJECT
public:
    enum Shape {
        Minimize,
        Maximize,
        Close,
    };
    CaptionButton(Shape shape, const QString &name, QWidget *parent);

protected:
    void paintEvent(QPaintEvent *event) override;

private:
    Shape m_shape;
};

/** Tabs that are all the same width, and narrower when there is no room. */
class Tabs : public QTabBar
{
    Q_OBJECT
public:
    explicit Tabs(QWidget *parent);

    /** The room that all of them can take. */
    void setRoom(int width);
    QColor tabColor(int index) const;
    void setTabColor(int index, const QColor &color);
    QColor tabSurfaceColor(int index) const;
    void setTabSurfaceColor(int index, const QColor &color);
    void setDropInsertIndex(int index);
    void clearDropIndicator();
    QPixmap makeDragPreview(int index) const;

    QSize sizeHint() const override;
    QSize minimumSizeHint() const override;

Q_SIGNALS:
    void menuRequested(int index, const QPoint &position);
    void renameRequested(int index);
    void tabDragStarted(int index, int previousIndex, const QPoint &hotSpot);
    void tabBarDropReceived(int insertIndex);

protected:
    QSize tabSizeHint(int index) const override;
    QSize minimumTabSizeHint(int index) const override;
    void initStyleOption(QStyleOptionTab *option, int tabIndex) const override;
    void tabInserted(int index) override;
    void tabRemoved(int index) override;
    void paintEvent(QPaintEvent *event) override;
    void mousePressEvent(QMouseEvent *event) override;
    void mouseMoveEvent(QMouseEvent *event) override;
    void mouseReleaseEvent(QMouseEvent *event) override;
    void mouseDoubleClickEvent(QMouseEvent *event) override;
    void contextMenuEvent(QContextMenuEvent *event) override;
    void dragEnterEvent(QDragEnterEvent *event) override;
    void dragMoveEvent(QDragMoveEvent *event) override;
    void dragLeaveEvent(QDragLeaveEvent *event) override;
    void dropEvent(QDropEvent *event) override;

private:
    void updateCloseButtons();
    int dropSlotForX(int x) const;
    bool isOnCloseButton(int index, const QPoint &pos) const;

    int m_room = 0;
    int m_middle = -1;
    int m_previousTab = -1;
    bool m_dragPressed = false;
    QPoint m_dragStart;
    int m_dropInsertIndex = -1;
    int m_hoverSwitchIndex = -1;
    QTimer *m_hoverTimer = nullptr;
};

/** The tabs, the button for one more, the menu and the buttons of the window. What is empty moves it. */
class TitleBar : public QWidget
{
    Q_OBJECT
public:
    explicit TitleBar(QMenu *menu, QWidget *parent);

    Tabs *tabs() const;
    void beginRename(int index, const QString &currentName, const QString &placeholder);
    void cancelRename();

Q_SIGNALS:
    void newTabRequested();
    void renameCommitted(int index, const QString &name);
    void renameFinished();

protected:
    bool eventFilter(QObject *watched, QEvent *event) override;
    void mousePressEvent(QMouseEvent *event) override;
    void mouseMoveEvent(QMouseEvent *event) override;
    void mouseReleaseEvent(QMouseEvent *event) override;
    void mouseDoubleClickEvent(QMouseEvent *event) override;
    void resizeEvent(QResizeEvent *event) override;
    void dragEnterEvent(QDragEnterEvent *event) override;
    void dragMoveEvent(QDragMoveEvent *event) override;
    void dragLeaveEvent(QDragLeaveEvent *event) override;
    void dropEvent(QDropEvent *event) override;

private:
    QToolButton *makeButton(const QString &icon, const QString &name);
    void finishRename(bool commit);

    Tabs *m_tabs;
    int m_taken = 0;
    QPoint m_pressed;
    bool m_held = false;
    QLineEdit *m_renameEdit = nullptr;
    int m_renameIndex = -1;
    bool m_renaming = false;
};
