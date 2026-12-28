#include "page.h"
#include "pane.h"

#include <QApplication>
#include <QSplitter>
#include <QVBoxLayout>

#include <limits>

namespace
{
QSplitter *makeSplitter(Qt::Orientation orientation)
{
    auto *splitter = new QSplitter(orientation);
    splitter->setChildrenCollapsible(false);
    splitter->setHandleWidth(1); // Qt takes the mouse a bit further than the line
    return splitter;
}

void share(QSplitter *splitter)
{
    splitter->setSizes(QList<int>(splitter->count(), 10000));
}
}

Page::Page(const Command &command, const QList<QAction *> &actions, QWidget *parent)
    : QWidget(parent)
    , m_actions(actions)
    , m_root(makeSplitter(Qt::Horizontal))
{
    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins({});
    layout->addWidget(m_root);
    m_current = makePane(command);
    m_root->addWidget(m_current);
    setFocusProxy(m_current);

    connect(qApp, &QApplication::focusChanged, this, [this](QWidget *, QWidget *now) {
        for (QWidget *widget = now; widget && widget != this; widget = widget->parentWidget()) {
            if (auto *pane = qobject_cast<Pane *>(widget); pane && isAncestorOf(pane)) {
                if (pane != m_current) {
                    m_current = pane;
                    setFocusProxy(pane);
                    Q_EMIT titleChanged();
                }
                return;
            }
        }
    });
}

Pane *Page::makePane(const Command &command)
{
    auto *pane = new Pane(command, m_actions);
    connect(pane, &Pane::titleChanged, this, [this, pane] {
        if (pane == m_current) {
            Q_EMIT titleChanged();
        }
    });
    connect(pane, &Pane::finished, this, [this, pane] {
        remove(pane);
    });
    return pane;
}

Pane *Page::current() const
{
    return m_current;
}

QList<Pane *> Page::panes() const
{
    return findChildren<Pane *>();
}

QString Page::title() const
{
    return m_current ? m_current->title() : QString();
}

void Page::split(Qt::Orientation orientation)
{
    if (!m_current) {
        return;
    }
    // When it changes place it loses the keyboard, and with it stops being the current one.
    Pane *pane = m_current;
    auto *place = qobject_cast<QSplitter *>(pane->parentWidget());
    if (place->count() == 1) {
        place->setOrientation(orientation);
    }
    Pane *added = makePane({.folder = pane->folder(), .program = {}, .profile = {}});
    if (place->orientation() == orientation) {
        place->insertWidget(place->indexOf(pane) + 1, added);
        share(place);
    } else {
        const QList<int> sizes = place->sizes();
        auto *inner = makeSplitter(orientation);
        place->replaceWidget(place->indexOf(pane), inner);
        inner->addWidget(pane);
        inner->addWidget(added);
        pane->show();
        share(inner);
        place->setSizes(sizes);
    }
    added->setFocus();
}

void Page::closeCurrent()
{
    if (m_current) {
        remove(m_current);
    }
}

void Page::remove(Pane *pane)
{
    auto *place = qobject_cast<QSplitter *>(pane->parentWidget());
    pane->disconnect(this);
    if (pane == m_current) {
        m_current = nullptr;
    }
    pane->hide();
    pane->setParent(nullptr);
    pane->deleteLater();

    // One that is left with a single thing inside is not needed.
    if (place != m_root && place->count() == 1) {
        auto *outer = qobject_cast<QSplitter *>(place->parentWidget());
        const QList<int> sizes = outer->sizes();
        QWidget *left = place->widget(0);
        outer->replaceWidget(outer->indexOf(place), left);
        left->show();
        outer->setSizes(sizes);
        place->deleteLater();
    }

    const QList<Pane *> rest = panes();
    if (rest.isEmpty()) {
        Q_EMIT finished();
    } else if (!m_current) {
        m_current = rest.last();
        setFocusProxy(m_current);
        m_current->setFocus();
        Q_EMIT titleChanged();
    }
}

void Page::moveFocus(Qt::ArrowType side)
{
    if (!m_current) {
        return;
    }
    const auto place = [this](const Pane *pane) {
        return QRect(pane->mapTo(this, QPoint()), pane->size());
    };
    const QRect from = place(m_current);
    Pane *best = nullptr;
    int closest = std::numeric_limits<int>::max();
    for (Pane *pane : panes()) {
        const QRect to = place(pane);
        const bool beside = to.top() <= from.bottom() && to.bottom() >= from.top();
        const bool above = to.left() <= from.right() && to.right() >= from.left();
        int away = -1;
        switch (side) {
        case Qt::LeftArrow:
            away = beside ? from.left() - to.right() : -1;
            break;
        case Qt::RightArrow:
            away = beside ? to.left() - from.right() : -1;
            break;
        case Qt::UpArrow:
            away = above ? from.top() - to.bottom() : -1;
            break;
        case Qt::DownArrow:
            away = above ? to.top() - from.bottom() : -1;
            break;
        case Qt::NoArrow:
            break;
        }
        if (pane != m_current && away > 0 && away < closest) {
            best = pane;
            closest = away;
        }
    }
    if (best) {
        best->setFocus();
    }
}
