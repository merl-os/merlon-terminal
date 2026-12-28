#pragma once

#include "command.h"

#include <QPointer>
#include <QWidget>

class Pane;
class QAction;
class QSplitter;

/** What a tab holds: one terminal, or several side by side. */
class Page : public QWidget
{
    Q_OBJECT
public:
    explicit Page(const Command &command, const QList<QAction *> &actions, QWidget *parent = nullptr);

    /** The one with the keyboard, or the last one that had it. */
    Pane *current() const;
    QList<Pane *> panes() const;
    QString title() const;
    /** Puts another one next to the current one, in its folder. */
    void split(Qt::Orientation orientation);
    void closeCurrent();
    /** The keyboard goes to the closest one on that side, if there is one. */
    void moveFocus(Qt::ArrowType side);

Q_SIGNALS:
    void titleChanged();
    void finished();

private:
    Pane *makePane(const Command &command);
    void remove(Pane *pane);

    QList<QAction *> m_actions;
    QSplitter *m_root;
    QPointer<Pane> m_current;
};
