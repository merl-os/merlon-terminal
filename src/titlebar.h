#pragma once

#include <QAbstractButton>
#include <QTabBar>
#include <QToolButton>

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
    QSize sizeHint() const override;
    QSize minimumSizeHint() const override;

Q_SIGNALS:
    void menuRequested(int index, const QPoint &position);

protected:
    QSize tabSizeHint(int index) const override;
    QSize minimumTabSizeHint(int index) const override;
    void tabInserted(int index) override;
    void mousePressEvent(QMouseEvent *event) override;
    void mouseReleaseEvent(QMouseEvent *event) override;
    void contextMenuEvent(QContextMenuEvent *event) override;

private:
    int m_room = 0;
    int m_middle = -1;
};

/** The tabs, the button for one more, the menu and the buttons of the window. What is empty moves it. */
class TitleBar : public QWidget
{
    Q_OBJECT
public:
    explicit TitleBar(QMenu *menu, QWidget *parent);

    Tabs *tabs() const;

Q_SIGNALS:
    void newTabRequested();

protected:
    void mousePressEvent(QMouseEvent *event) override;
    void mouseMoveEvent(QMouseEvent *event) override;
    void mouseReleaseEvent(QMouseEvent *event) override;
    void mouseDoubleClickEvent(QMouseEvent *event) override;
    void resizeEvent(QResizeEvent *event) override;

private:
    QToolButton *makeButton(const QString &icon, const QString &name);

    Tabs *m_tabs;
    int m_taken = 0;
    QPoint m_pressed;
    bool m_held = false;
};
