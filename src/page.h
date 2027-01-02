#pragma once

#include "command.h"

#include <QColor>
#include <QPointer>
#include <QWidget>

class DropOverlay;
class Pane;
class QAction;
class QSplitter;

/** What a tab holds: one terminal, or several side by side. */
class Page : public QWidget
{
    Q_OBJECT
public:
    explicit Page(const Command &command, const QList<QAction *> &actions, QWidget *parent = nullptr);
    explicit Page(Pane *pane, const QList<QAction *> &actions, QWidget *parent = nullptr);

    /** The one with the keyboard, or the last one that had it. */
    Pane *current() const;
    QList<Pane *> panes() const;
    QString title() const;
    /** The title reported by the active pane's shell, ignoring any custom tab name. */
    QString autoTitle() const;
    QString customTitle() const;
    void setCustomTitle(const QString &title);

    QColor tabColor() const;
    void setTabColor(const QColor &color);

    /** The colour scheme shared by this tab, or empty when mixed/default. */
    QString colorScheme() const;
    /** Background colour of the active pane's explicitly chosen theme, or invalid when default. */
    QColor backgroundColor() const;
    void setColorScheme(const QString &id);
    void resetTheme();

    /** Puts another one next to the current one, in its folder. */
    void split(Qt::Orientation orientation);
    void splitPane(Pane *pane, Qt::Orientation orientation);
    void closeCurrent();
    void closePane(Pane *pane);
    /** Removes a pane from this tab without destroying it, returning it for transfer. */
    Pane *takePane(Pane *pane);
    /** Removes the whole splitter tree (or single pane) without destroying any panes. */
    QWidget *takeContent();
    /** Inserts a transferred pane or splitter tree next to target on the given side. */
    void insertContent(QWidget *content, Pane *target, Qt::Edge side);

    /** The keyboard goes to the closest one on that side, if there is one. */
    void moveFocus(Qt::ArrowType side);
    void setWindowActions(const QList<QAction *> &actions);
    void updateCanDetach(bool windowHasMultipleTabs);
    void setDropOverlayEnabled(bool enabled);

Q_SIGNALS:
    void titleChanged();
    void tabColorChanged();
    void themeChanged();
    void layoutChanged();
    void finished();
    void paneDetachToTabRequested(Pane *pane);
    void paneDetachToWindowRequested(Pane *pane);
    void paneCloseRequested(Pane *pane);
    void paneMenuRequested(Pane *pane, const QPoint &globalPos);
    void paneDragRequested(Pane *pane, const QPoint &hotSpot);
    void dropReceived(Pane *targetPane, Qt::Edge side);

protected:
    void resizeEvent(QResizeEvent *event) override;

private:
    void init(Pane *initial);
    Pane *makePane(const Command &command);
    void adoptPane(Pane *pane);
    void collapseIfNeeded(QSplitter *place);
    void updatePaneHeaders();
    void remove(Pane *pane);

    QList<QAction *> m_actions;
    QSplitter *m_root;
    QPointer<Pane> m_current;
    DropOverlay *m_overlay = nullptr;
    QString m_customTitle;
    QColor m_tabColor;
    bool m_windowHasMultipleTabs = false;
};
