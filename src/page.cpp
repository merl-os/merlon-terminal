#include "page.h"
#include "dockdrag.h"
#include "pane.h"

#include <KLocalizedString>
#include <QApplication>
#include <QDragEnterEvent>
#include <QDragLeaveEvent>
#include <QDragMoveEvent>
#include <QDropEvent>
#include <QMimeData>
#include <QPainter>
#include <QPainterPath>
#include <QSplitter>
#include <QVBoxLayout>

#include <algorithm>
#include <limits>

using namespace Qt::StringLiterals;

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

Qt::Edge dropEdgeForPoint(const QRect &rect, const QPoint &point)
{
    if (rect.width() <= 0 || rect.height() <= 0) {
        return Qt::RightEdge;
    }
    const qreal nx = std::clamp((point.x() - rect.left()) / qreal(rect.width()), 0.0, 1.0);
    const qreal ny = std::clamp((point.y() - rect.top()) / qreal(rect.height()), 0.0, 1.0);
    const qreal left = nx;
    const qreal right = 1.0 - nx;
    const qreal top = ny;
    const qreal bottom = 1.0 - ny;
    const qreal best = std::min({left, right, top, bottom});
    if (best == left) {
        return Qt::LeftEdge;
    }
    if (best == right) {
        return Qt::RightEdge;
    }
    if (best == top) {
        return Qt::TopEdge;
    }
    return Qt::BottomEdge;
}

QRectF halfRect(const QRect &rect, Qt::Edge side)
{
    QRectF r(rect);
    switch (side) {
    case Qt::LeftEdge:
        r.setWidth(r.width() / 2.0);
        break;
    case Qt::RightEdge:
        r.setLeft(r.left() + r.width() / 2.0);
        break;
    case Qt::TopEdge:
        r.setHeight(r.height() / 2.0);
        break;
    case Qt::BottomEdge:
        r.setTop(r.top() + r.height() / 2.0);
        break;
    }
    return r.adjusted(6, 6, -6, -6);
}

QString sideLabel(Qt::Edge side)
{
    switch (side) {
    case Qt::LeftEdge:
        return i18nc("@info:tooltip drop zone", "Split Left");
    case Qt::RightEdge:
        return i18nc("@info:tooltip drop zone", "Split Right");
    case Qt::TopEdge:
        return i18nc("@info:tooltip drop zone", "Split Up");
    case Qt::BottomEdge:
        return i18nc("@info:tooltip drop zone", "Split Down");
    }
    return {};
}
}

/** Translucent overlay shown over a page only while dragging a tab or split pane. */
class DropOverlay : public QWidget
{
public:
    explicit DropOverlay(Page *page)
        : QWidget(page)
        , m_page(page)
    {
        setAcceptDrops(true);
        setAttribute(Qt::WA_NoSystemBackground);
        setAttribute(Qt::WA_TranslucentBackground);
        hide();
    }

    void clearTarget()
    {
        if (m_targetPane) {
            m_targetPane = nullptr;
            update();
        }
    }

protected:
    void dragEnterEvent(QDragEnterEvent *event) override
    {
        if (!event->mimeData()->hasFormat(QString::fromLatin1(DockDrag::mimeType))) {
            event->ignore();
            return;
        }
        DockDrag::instance().enterTarget(this);
        updateTarget(event->position().toPoint());
        if (m_targetPane) {
            event->acceptProposedAction();
        } else {
            event->ignore();
        }
    }

    void dragMoveEvent(QDragMoveEvent *event) override
    {
        if (!event->mimeData()->hasFormat(QString::fromLatin1(DockDrag::mimeType))) {
            event->ignore();
            return;
        }
        updateTarget(event->position().toPoint());
        if (m_targetPane) {
            event->acceptProposedAction();
        } else {
            event->ignore();
        }
    }

    void dragLeaveEvent(QDragLeaveEvent *) override
    {
        DockDrag::instance().leaveTarget(this);
        clearTarget();
    }

    void dropEvent(QDropEvent *event) override
    {
        DockDrag::instance().leaveTarget(this);
        updateTarget(event->position().toPoint());
        if (m_targetPane) {
            Pane *target = m_targetPane;
            const Qt::Edge side = m_side;
            clearTarget();
            DockDrag::instance().markDropped();
            event->acceptProposedAction();
            Q_EMIT m_page->dropReceived(target, side);
            return;
        }
        event->ignore();
    }

    void paintEvent(QPaintEvent *) override
    {
        if (!m_targetPane) {
            return;
        }
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing);

        const QRect paneRect(m_targetPane->mapTo(m_page, QPoint()), m_targetPane->size());
        const QRectF zone = halfRect(paneRect, m_side);
        if (zone.width() < 8 || zone.height() < 8) {
            return;
        }

        const QColor accent = palette().color(QPalette::Active, QPalette::Highlight);
        QColor fill = accent;
        fill.setAlphaF(0.22);
        QColor stroke = accent;
        stroke.setAlphaF(0.88);
        painter.setBrush(fill);
        painter.setPen(QPen(stroke, 2.0));
        painter.drawRoundedRect(zone, 8, 8);

        const QString text = sideLabel(m_side);
        QFont font = this->font();
        font.setBold(true);
        painter.setFont(font);
        const QSize textSize = painter.fontMetrics().size(Qt::TextSingleLine, text);
        QRectF pill(0, 0, textSize.width() + 24, textSize.height() + 12);
        pill.moveCenter(zone.center());
        if (zone.contains(pill)) {
            QColor pillBg = accent;
            pillBg.setAlphaF(0.92);
            painter.setPen(Qt::NoPen);
            painter.setBrush(pillBg);
            painter.drawRoundedRect(pill, pill.height() / 2.0, pill.height() / 2.0);
            painter.setPen(Pane::contrastingInk(accent));
            painter.drawText(pill, Qt::AlignCenter, text);
        }
    }

private:
    void updateTarget(const QPoint &pos)
    {
        const DragPayload &payload = DockDrag::instance().payload();
        // Cannot merge a whole tab into itself.
        if (!payload.sourcePane && payload.sourcePage == m_page) {
            clearTarget();
            return;
        }

        Pane *hit = nullptr;
        for (Pane *pane : m_page->panes()) {
            const QRect rect(pane->mapTo(m_page, QPoint()), pane->size());
            if (rect.contains(pos)) {
                hit = pane;
                break;
            }
        }
        // Cannot split a pane into itself.
        if (hit && hit == payload.sourcePane) {
            hit = nullptr;
        }

        Qt::Edge side = m_side;
        if (hit) {
            const QRect rect(hit->mapTo(m_page, QPoint()), hit->size());
            side = dropEdgeForPoint(rect, pos);
        }
        if (hit != m_targetPane || (hit && side != m_side)) {
            m_targetPane = hit;
            m_side = side;
            update();
        }
    }

    Page *m_page;
    QPointer<Pane> m_targetPane;
    Qt::Edge m_side = Qt::RightEdge;
};

Page::Page(const Command &command, const QList<QAction *> &actions, QWidget *parent)
    : QWidget(parent)
    , m_actions(actions)
    , m_root(makeSplitter(Qt::Horizontal))
{
    init(makePane(command));
}

Page::Page(Pane *pane, const QList<QAction *> &actions, QWidget *parent)
    : QWidget(parent)
    , m_actions(actions)
    , m_root(makeSplitter(Qt::Horizontal))
{
    adoptPane(pane);
    init(pane);
}

void Page::init(Pane *initial)
{
    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins({});
    layout->addWidget(m_root);

    m_current = initial;
    if (m_current) {
        m_root->addWidget(m_current);
        m_current->show();
        setFocusProxy(m_current);
    }
    m_overlay = new DropOverlay(this);
    updatePaneHeaders();

    connect(qApp, &QApplication::focusChanged, this, [this](QWidget *, QWidget *now) {
        for (QWidget *widget = now; widget && widget != this; widget = widget->parentWidget()) {
            if (auto *pane = qobject_cast<Pane *>(widget); pane && isAncestorOf(pane)) {
                if (pane != m_current) {
                    if (m_current) {
                        m_current->setActive(false);
                    }
                    m_current = pane;
                    m_current->setActive(true);
                    setFocusProxy(pane);
                    Q_EMIT titleChanged();
                    Q_EMIT themeChanged();
                }
                return;
            }
        }
    });
}

Pane *Page::makePane(const Command &command)
{
    auto *pane = new Pane(command, m_actions);
    adoptPane(pane);
    return pane;
}

void Page::adoptPane(Pane *pane)
{
    if (!pane) {
        return;
    }
    pane->disconnect(this);
    pane->setWindowActions(m_actions);
    connect(pane, &Pane::titleChanged, this, [this, pane] {
        if (pane == m_current) {
            Q_EMIT titleChanged();
        }
    });
    connect(pane, &Pane::themeChanged, this, [this] {
        Q_EMIT themeChanged();
    });
    connect(pane, &Pane::finished, this, [this, pane] {
        remove(pane);
    });
    connect(pane, &Pane::detachToTabRequested, this, [this, pane] {
        Q_EMIT paneDetachToTabRequested(pane);
    });
    connect(pane, &Pane::detachToWindowRequested, this, [this, pane] {
        Q_EMIT paneDetachToWindowRequested(pane);
    });
    connect(pane, &Pane::closeRequested, this, [this, pane] {
        Q_EMIT paneCloseRequested(pane);
    });
    connect(pane, &Pane::menuRequested, this, [this, pane](const QPoint &pos) {
        Q_EMIT paneMenuRequested(pane, pos);
    });
    connect(pane, &Pane::dragRequested, this, [this, pane](const QPoint &hotSpot) {
        Q_EMIT paneDragRequested(pane, hotSpot);
    });
}

Pane *Page::current() const
{
    return m_current;
}

QList<Pane *> Page::panes() const
{
    return findChildren<Pane *>();
}

QString Page::autoTitle() const
{
    return m_current ? m_current->title() : QString();
}

QString Page::title() const
{
    return !m_customTitle.isEmpty() ? m_customTitle : autoTitle();
}

QString Page::customTitle() const
{
    return m_customTitle;
}

void Page::setCustomTitle(const QString &title)
{
    const QString cleaned = title.trimmed();
    if (cleaned != m_customTitle) {
        m_customTitle = cleaned;
        Q_EMIT titleChanged();
    }
}

QColor Page::tabColor() const
{
    return m_tabColor;
}

void Page::setTabColor(const QColor &color)
{
    if (color != m_tabColor) {
        m_tabColor = color;
        Q_EMIT tabColorChanged();
    }
}

QString Page::colorScheme() const
{
    const QList<Pane *> all = panes();
    if (all.isEmpty()) {
        return {};
    }
    const QString first = all.first()->colorScheme();
    for (const Pane *pane : all) {
        if (pane->colorScheme().compare(first, Qt::CaseInsensitive) != 0) {
            return {};
        }
    }
    return first;
}

QColor Page::backgroundColor() const
{
    return m_current ? m_current->backgroundColor() : QColor();
}

void Page::setColorScheme(const QString &id)
{
    for (Pane *pane : panes()) {
        pane->setColorScheme(id);
    }
}

void Page::resetTheme()
{
    for (Pane *pane : panes()) {
        pane->resetTheme();
    }
}

void Page::split(Qt::Orientation orientation)
{
    splitPane(m_current, orientation);
}

void Page::splitPane(Pane *pane, Qt::Orientation orientation)
{
    if (!pane || !isAncestorOf(pane)) {
        return;
    }
    // When it changes place it loses the keyboard, and with it stops being the current one.
    Pane *added = makePane({
        .folder = pane->folder(),
        .program = {},
        .profile = pane->followsTheme() ? QString() : pane->profile(),
        .colorScheme = pane->colorScheme(),
    });
    const Qt::Edge side = orientation == Qt::Horizontal ? Qt::RightEdge : Qt::BottomEdge;
    insertContent(added, pane, side);
}

void Page::closeCurrent()
{
    if (m_current) {
        remove(m_current);
    }
}

void Page::closePane(Pane *pane)
{
    if (pane && isAncestorOf(pane)) {
        remove(pane);
    }
}

Pane *Page::takePane(Pane *pane)
{
    if (!pane || !isAncestorOf(pane)) {
        return nullptr;
    }
    auto *place = qobject_cast<QSplitter *>(pane->parentWidget());
    pane->disconnect(this);
    if (pane == m_current) {
        m_current = nullptr;
    }
    pane->hide();
    pane->setParent(nullptr);
    collapseIfNeeded(place);

    const QList<Pane *> rest = panes();
    if (!rest.isEmpty() && !m_current) {
        m_current = rest.last();
        setFocusProxy(m_current);
        m_current->setFocus();
    }
    updatePaneHeaders();
    Q_EMIT layoutChanged();
    Q_EMIT titleChanged();
    Q_EMIT themeChanged();
    return pane;
}

QWidget *Page::takeContent()
{
    const QList<Pane *> all = panes();
    for (Pane *pane : all) {
        pane->disconnect(this);
    }
    m_current = nullptr;

    QWidget *taken = nullptr;
    if (all.size() == 1 && m_root->count() == 1 && m_root->widget(0) == all.first()) {
        taken = all.first();
        taken->hide();
        taken->setParent(nullptr);
    } else {
        taken = m_root;
        layout()->removeWidget(m_root);
        m_root->hide();
        m_root->setParent(nullptr);
        m_root = makeSplitter(Qt::Horizontal);
        layout()->addWidget(m_root);
    }
    return taken;
}

void Page::insertContent(QWidget *content, Pane *target, Qt::Edge side)
{
    if (!content) {
        return;
    }
    if (!target || !isAncestorOf(target)) {
        target = m_current;
    }

    QList<Pane *> incoming;
    if (auto *single = qobject_cast<Pane *>(content)) {
        incoming.append(single);
    } else {
        incoming = content->findChildren<Pane *>();
    }
    for (Pane *pane : incoming) {
        adoptPane(pane);
    }

    if (!target) {
        m_root->addWidget(content);
        content->show();
    } else {
        const Qt::Orientation orientation = (side == Qt::LeftEdge || side == Qt::RightEdge) ? Qt::Horizontal : Qt::Vertical;
        const bool before = (side == Qt::LeftEdge || side == Qt::TopEdge);
        auto *place = qobject_cast<QSplitter *>(target->parentWidget());
        if (place->count() == 1) {
            place->setOrientation(orientation);
        }
        if (place->orientation() == orientation) {
            place->insertWidget(place->indexOf(target) + (before ? 0 : 1), content);
            content->show();
            share(place);
        } else {
            const QList<int> sizes = place->sizes();
            auto *inner = makeSplitter(orientation);
            place->replaceWidget(place->indexOf(target), inner);
            if (before) {
                inner->addWidget(content);
                inner->addWidget(target);
            } else {
                inner->addWidget(target);
                inner->addWidget(content);
            }
            content->show();
            target->show();
            share(inner);
            place->setSizes(sizes);
        }
    }

    for (Pane *pane : incoming) {
        pane->show();
    }
    if (!incoming.isEmpty()) {
        if (m_current) {
            m_current->setActive(false);
        }
        m_current = incoming.first();
        setFocusProxy(m_current);
        m_current->setFocus();
    }
    updatePaneHeaders();
    Q_EMIT layoutChanged();
    Q_EMIT titleChanged();
    Q_EMIT themeChanged();
}

void Page::collapseIfNeeded(QSplitter *place)
{
    // A nested splitter left with a single child (or empty) is no longer needed.
    while (place && place != m_root && place->count() <= 1) {
        auto *outer = qobject_cast<QSplitter *>(place->parentWidget());
        if (!outer) {
            break;
        }
        const QList<int> sizes = outer->sizes();
        if (place->count() == 1) {
            QWidget *left = place->widget(0);
            outer->replaceWidget(outer->indexOf(place), left);
            left->show();
            outer->setSizes(sizes);
        } else {
            place->setParent(nullptr);
        }
        place->deleteLater();
        place = outer;
    }
    // If m_root itself holds only a single nested splitter, collapse it into m_root.
    while (m_root->count() == 1) {
        auto *child = qobject_cast<QSplitter *>(m_root->widget(0));
        if (!child) {
            break;
        }
        m_root->setOrientation(child->orientation());
        const QList<int> childSizes = child->sizes();
        QList<QWidget *> moved;
        while (child->count() > 0) {
            QWidget *w = child->widget(0);
            w->setParent(nullptr);
            moved.append(w);
        }
        child->setParent(nullptr);
        child->deleteLater();
        for (QWidget *w : moved) {
            m_root->addWidget(w);
            w->show();
        }
        if (!childSizes.isEmpty()) {
            m_root->setSizes(childSizes);
        }
    }
}

void Page::updatePaneHeaders()
{
    const QList<Pane *> all = panes();
    const bool several = all.size() > 1;
    for (Pane *pane : all) {
        pane->setShowHeader(several);
        pane->setActive(pane == m_current);
        pane->setCanDetach(several, several || m_windowHasMultipleTabs);
    }
    if (m_overlay && m_overlay->isVisible()) {
        m_overlay->raise();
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

    collapseIfNeeded(place);

    const QList<Pane *> rest = panes();
    if (rest.isEmpty()) {
        Q_EMIT finished();
    } else {
        if (!m_current) {
            m_current = rest.last();
            setFocusProxy(m_current);
            m_current->setFocus();
        }
        updatePaneHeaders();
        Q_EMIT layoutChanged();
        Q_EMIT titleChanged();
        Q_EMIT themeChanged();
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

void Page::setWindowActions(const QList<QAction *> &actions)
{
    m_actions = actions;
    for (Pane *pane : panes()) {
        pane->setWindowActions(actions);
    }
}

void Page::updateCanDetach(bool windowHasMultipleTabs)
{
    m_windowHasMultipleTabs = windowHasMultipleTabs;
    const QList<Pane *> all = panes();
    const bool several = all.size() > 1;
    for (Pane *pane : all) {
        pane->setCanDetach(several, several || windowHasMultipleTabs);
    }
}

void Page::setDropOverlayEnabled(bool enabled)
{
    if (!m_overlay) {
        return;
    }
    m_overlay->clearTarget();
    m_overlay->setGeometry(rect());
    m_overlay->setVisible(enabled);
    if (enabled) {
        m_overlay->raise();
    }
}

void Page::resizeEvent(QResizeEvent *event)
{
    QWidget::resizeEvent(event);
    if (m_overlay) {
        m_overlay->setGeometry(rect());
    }
}
