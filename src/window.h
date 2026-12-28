#pragma once

#include "command.h"

#include <QWidget>

class KActionCollection;
class Page;
class QMenu;
class QStackedWidget;
class TitleBar;

class Window : public QWidget
{
    Q_OBJECT
public:
    explicit Window(const Command &command, QWidget *parent = nullptr);

    int count() const;
    Page *page(int index) const;
    Page *current() const;
    void addTab(const Command &command);
    /** Asks first if a program would be lost. */
    bool closeTab(int index);
    void selectTab(int index);
    QMenu *menu() const;
    QAction *action(const QString &name) const;

protected:
    void closeEvent(QCloseEvent *event) override;
    void paintEvent(QPaintEvent *event) override;
    void resizeEvent(QResizeEvent *event) override;
    void changeEvent(QEvent *event) override;

private:
    void makeActions();
    void showTabMenu(int index, const QPoint &position);
    void fillProfiles(QMenu *menu);
    int indexOf(const Page *page) const;
    void updateTitle(const Page *page);
    void updateShape();
    bool mayClose(const QList<Page *> &pages, const QString &question, const QString &button);

    QMenu *m_menu;
    TitleBar *m_bar;
    QStackedWidget *m_pages;
};
