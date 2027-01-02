#include "titlebar.h"
#include "dockdrag.h"
#include "frame.h"
#include "pane.h"

#include <KColorScheme>
#include <KLocalizedString>
#include <QApplication>
#include <QDragEnterEvent>
#include <QDragLeaveEvent>
#include <QDragMoveEvent>
#include <QDropEvent>
#include <QHBoxLayout>
#include <QKeyEvent>
#include <QLineEdit>
#include <QMenu>
#include <QMimeData>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QProxyStyle>
#include <QStyleOptionTab>
#include <QTimer>
#include <QVariantList>
#include <QWindow>

#include <algorithm>
#include <cmath>

using namespace Qt::StringLiterals;

namespace
{
constexpr int s_height = 44;
constexpr int s_tabHeight = 37;
constexpr int s_captionWidth = 46;
constexpr int s_widestTab = 256;
constexpr int s_narrowestTab = 64;
constexpr int s_foot = 8; // how far the open tab opens out at the bottom, and how round it is at the top
constexpr int s_iconSize = 16;
constexpr int s_iconGap = 10;
constexpr qreal s_glyph = 10;
constexpr qreal s_inactiveColorAlpha = 0.60;
constexpr qreal s_hoverColorAlpha = 0.80;
constexpr QColor s_closeHovered(0xC4, 0x2B, 0x1C);
constexpr QColor s_closePressed(0xB4, 0x27, 0x1A);

QColor blendOver(const QColor &fg, const QColor &bg, qreal alpha)
{
    const auto mix = [alpha](int a, int b) {
        return std::clamp(int(std::round(a * alpha + b * (1.0 - alpha))), 0, 255);
    };
    return QColor(mix(fg.red(), bg.red()), mix(fg.green(), bg.green()), mix(fg.blue(), bg.blue()));
}

/**
 * How the tabs are drawn. The theme makes them for the pages of a dialog: low, and with a line around. These take
 * almost the whole bar, and the open one is a single surface with the terminal below it.
 */
class TabStyle : public QProxyStyle
{
public:
    /** The tab without the room of its feet, which go under those next to it. */
    static QRect body(const QStyleOption *option)
    {
        return option->rect.adjusted(s_foot / 2, 0, -s_foot / 2, 0);
    }

    void drawControl(ControlElement element, const QStyleOption *option, QPainter *painter, const QWidget *widget) const override
    {
        const auto *tab = qstyleoption_cast<const QStyleOptionTab *>(option);
        if (!tab || (element != CE_TabBarTab && element != CE_TabBarTabShape && element != CE_TabBarTabLabel)) {
            QProxyStyle::drawControl(element, option, painter, widget);
            return;
        }
        painter->save();
        painter->setRenderHint(QPainter::Antialiasing);
        if (element != CE_TabBarTabLabel) {
            drawShape(*tab, painter);
        }
        if (element != CE_TabBarTabShape) {
            drawLabel(*tab, painter);
        }
        painter->restore();
    }

    void drawPrimitive(PrimitiveElement element, const QStyleOption *option, QPainter *painter, const QWidget *widget) const override
    {
        if (element != PE_IndicatorTabClose) {
            QProxyStyle::drawPrimitive(element, option, painter, widget);
            return;
        }
        // The same cross as that of the window: in some icon themes, that of a tab is red.
        painter->save();
        painter->setRenderHint(QPainter::Antialiasing);
        QColor ink = widget ? widget->property("tabInk").value<QColor>() : QColor();
        if (!ink.isValid()) {
            ink = option->palette.color(QPalette::Active, QPalette::WindowText);
        }
        if (option->state & State_MouseOver) {
            QColor fill = ink;
            fill.setAlphaF(option->state & State_Sunken ? 0.14 : 0.08);
            painter->setPen(Qt::NoPen);
            painter->setBrush(fill);
            painter->drawRoundedRect(option->rect, 4, 4);
        }
        QRectF cross(0, 0, s_glyph, s_glyph);
        cross.moveCenter(QRectF(option->rect).center());
        painter->setPen(QPen(ink, 1.1));
        painter->drawLine(cross.topLeft(), cross.bottomRight());
        painter->drawLine(cross.topRight(), cross.bottomLeft());
        painter->restore();
    }

    QRect subElementRect(SubElement element, const QStyleOption *option, const QWidget *widget) const override
    {
        if (const auto *tab = qstyleoption_cast<const QStyleOptionTab *>(option); tab && element == SE_TabBarTabRightButton) {
            QRect place(QPoint(), tab->rightButtonSize);
            place.moveCenter(body(tab).center());
            place.moveRight(body(tab).right() - 8);
            return place;
        }
        return QProxyStyle::subElementRect(element, option, widget);
    }

    int pixelMetric(PixelMetric metric, const QStyleOption *option, const QWidget *widget) const override
    {
        switch (metric) {
        case PM_TabBarTabShiftHorizontal:
        case PM_TabBarTabShiftVertical:
        case PM_TabBarTabOverlap:
        case PM_TabBarBaseOverlap:
            return 0;
        default:
            return QProxyStyle::pixelMetric(metric, option, widget);
        }
    }

private:
    static QColor customTabColor(const QStyleOptionTab &tab)
    {
        const QColor c = tab.palette.color(QPalette::Active, QPalette::LinkVisited);
        return c.alpha() > 0 ? c : QColor();
    }

    static QColor surfaceTabColor(const QStyleOptionTab &tab)
    {
        const QColor c = tab.palette.color(QPalette::Active, QPalette::Link);
        return c.alpha() > 0 ? c : QColor();
    }

    static void drawShape(const QStyleOptionTab &tab, QPainter *painter)
    {
        const QRectF body = TabStyle::body(&tab);
        const QColor custom = customTabColor(tab);
        const QColor surface = surfaceTabColor(tab);
        QColor ink = tab.palette.color(QPalette::Active, QPalette::WindowText);
        if (tab.state & State_Selected) {
            // Round at the top, and opening out at the bottom until it meets the terminal.
            const qreal foot = s_foot / 2.0;
            const qreal round = s_foot;
            QPainterPath shape(QPointF(body.left() - foot, body.bottom()));
            shape.quadTo(QPointF(body.left(), body.bottom()), QPointF(body.left(), body.bottom() - foot));
            shape.lineTo(body.left(), body.top() + round);
            shape.arcTo(QRectF(body.left(), body.top(), 2 * round, 2 * round), 180, -90);
            shape.lineTo(body.right() - round, body.top());
            shape.arcTo(QRectF(body.right() - 2 * round, body.top(), 2 * round, 2 * round), 90, -90);
            shape.lineTo(body.right(), body.bottom() - foot);
            shape.quadTo(QPointF(body.right(), body.bottom()), QPointF(body.right() + foot, body.bottom()));
            if (custom.isValid()) {
                painter->fillPath(shape, custom);
            } else if (surface.isValid()) {
                painter->fillPath(shape, surface);
            } else {
                painter->fillPath(shape, KColorScheme(QPalette::Active, KColorScheme::View).background());
            }
            return;
        }
        if (custom.isValid()) {
            QColor fill = custom;
            fill.setAlphaF((tab.state & State_MouseOver) ? s_hoverColorAlpha : s_inactiveColorAlpha);
            QPainterPath shape;
            shape.addRoundedRect(body.adjusted(0, 3, 0, -3), 6, 6);
            painter->fillPath(shape, fill);
            return;
        }
        if (tab.state & State_MouseOver) {
            ink.setAlphaF(0.06);
            QPainterPath shape;
            shape.addRoundedRect(body.adjusted(0, 3, 0, -3), 6, 6);
            painter->fillPath(shape, ink);
            return;
        }
        // Between two that are closed, a line.
        const bool last = tab.position == QStyleOptionTab::End || tab.position == QStyleOptionTab::OnlyOneTab;
        const bool nextHasColor = tab.palette.color(QPalette::Active, QPalette::ToolTipBase).alpha() > 0;
        if (!last && tab.selectedPosition != QStyleOptionTab::NextIsSelected && !nextHasColor) {
            ink.setAlphaF(0.16);
            painter->fillRect(QRectF(tab.rect.right() + 0.0, body.center().y() - 9, 1, 16), ink);
        }
    }

    void drawLabel(const QStyleOptionTab &tab, QPainter *painter) const
    {
        QRect room = body(&tab).adjusted(12, 0, tab.rightButtonSize.isEmpty() ? -12 : -tab.rightButtonSize.width() - 14, 0);
        // When it is narrow, the name matters more than the icon.
        if (!tab.icon.isNull() && room.width() >= 60) {
            tab.icon.paint(painter, QRect(room.left(), room.center().y() - s_iconSize / 2 + 1, s_iconSize, s_iconSize));
            room.setLeft(room.left() + s_iconSize + s_iconGap);
        }
        const QColor custom = customTabColor(tab);
        const QColor surface = surfaceTabColor(tab);
        QColor ink = tab.palette.color(QPalette::Active, QPalette::WindowText);
        if (tab.state & State_Selected) {
            if (custom.isValid()) {
                ink = Pane::contrastingInk(custom);
            } else if (surface.isValid()) {
                ink = Pane::contrastingInk(surface);
            }
        } else if (custom.isValid()) {
            const QColor barBg = KColorScheme(QPalette::Active, KColorScheme::Window).background(KColorScheme::AlternateBackground).color();
            const qreal alpha = (tab.state & State_MouseOver) ? s_hoverColorAlpha : s_inactiveColorAlpha;
            ink = Pane::contrastingInk(blendOver(custom, barBg, alpha));
            if (!(tab.state & State_MouseOver)) {
                ink.setAlphaF(0.92);
            }
        } else {
            ink.setAlphaF(0.72);
        }
        painter->setPen(ink);
        // The one that Qt sends is already cut, for the room that the theme would have left.
        const QString text = tab.fontMetrics.elidedText(tab.text, Qt::ElideRight, room.width(), Qt::TextShowMnemonic);
        painter->drawText(room, Qt::AlignLeft | Qt::AlignVCenter | Qt::TextShowMnemonic | Qt::TextSingleLine, text);
    }
};
}

CaptionButton::CaptionButton(Shape shape, const QString &name, QWidget *parent)
    : QAbstractButton(parent)
    , m_shape(shape)
{
    setFixedSize(s_captionWidth, s_height);
    setAttribute(Qt::WA_Hover);
    setFocusPolicy(Qt::NoFocus);
    setAccessibleName(name);
    setToolTip(name);
}

void CaptionButton::paintEvent(QPaintEvent *)
{
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing);
    QColor ink = palette().color(QPalette::Active, QPalette::WindowText);
    if (!isActiveWindow()) {
        ink.setAlphaF(0.5);
    }
    if (underMouse()) {
        QColor fill = palette().color(QPalette::Active, QPalette::WindowText);
        ink = fill;
        fill.setAlphaF(isDown() ? 0.035 : 0.06);
        QPainterPath shape;
        shape.addRect(rect());
        if (m_shape == Close) {
            fill = isDown() ? s_closePressed : s_closeHovered;
            ink = Qt::white;
            // It is in the corner of the window, which is round.
            if (const qreal radius = Frame::radius(window()); radius > 0) {
                QPainterPath window;
                window.addRoundedRect(QRectF(rect()).adjusted(-radius, 0, 0, radius), radius - 1, radius - 1);
                shape = shape.intersected(window);
            }
        }
        painter.fillPath(shape, fill);
    }

    // Lines of whole pixels, also when the scale is not a whole number.
    const qreal scale = devicePixelRatioF();
    const qreal pixel = std::max(1.0, std::round(scale)) / scale;
    const auto snap = [scale](qreal value) {
        return std::round(value * scale) / scale;
    };
    const qreal size = snap(s_glyph);
    const QRectF box = QRectF(snap((width() - size) / 2), snap((height() - size) / 2), size, size).adjusted(pixel / 2, pixel / 2, -pixel / 2, -pixel / 2);
    painter.setPen(QPen(ink, pixel, Qt::SolidLine, Qt::FlatCap, Qt::MiterJoin));
    if (m_shape == Minimize) {
        const qreal y = std::floor(box.center().y() / pixel) * pixel + pixel / 2;
        painter.drawLine(QPointF(box.left() - pixel / 2, y), QPointF(box.right() + pixel / 2, y));
    } else if (m_shape == Close) {
        painter.setPen(QPen(ink, pixel * 1.1, Qt::SolidLine, Qt::SquareCap));
        painter.drawLine(box.topLeft(), box.bottomRight());
        painter.drawLine(box.topRight(), box.bottomLeft());
    } else if (window()->isMaximized()) {
        // Two sheets: the one behind only shows its top right corner.
        const qreal gap = 2 * pixel;
        painter.drawRoundedRect(box.adjusted(0, gap, -gap, 0), 1.2, 1.2);
        QPainterPath behind;
        behind.moveTo(box.left() + gap, box.top());
        behind.lineTo(box.right() - 2, box.top());
        behind.arcTo(QRectF(box.right() - 4, box.top(), 4, 4), 90, -90);
        behind.lineTo(box.right(), box.bottom() - gap);
        painter.drawPath(behind);
    } else {
        painter.drawRoundedRect(box, 1.2, 1.2);
    }
}

Tabs::Tabs(QWidget *parent)
    : QTabBar(parent)
    , m_hoverTimer(new QTimer(this))
{
    auto *style = new TabStyle;
    style->setParent(this);
    setStyle(style);
    setDocumentMode(true);
    setDrawBase(false);
    setExpanding(false);
    setTabsClosable(true);
    setMovable(true);
    setUsesScrollButtons(false);
    setElideMode(Qt::ElideNone); // TabStyle does it
    setIconSize({s_iconSize, s_iconSize});
    setFocusPolicy(Qt::NoFocus);
    setAcceptDrops(true);

    m_hoverTimer->setSingleShot(true);
    m_hoverTimer->setInterval(280);
    connect(m_hoverTimer, &QTimer::timeout, this, [this] {
        if (m_hoverSwitchIndex >= 0 && m_hoverSwitchIndex < count()) {
            setCurrentIndex(m_hoverSwitchIndex);
        }
    });
    connect(this, &QTabBar::currentChanged, this, &Tabs::updateCloseButtons);
    connect(this, &QTabBar::tabMoved, this, [this](int from, int to) {
        if (m_previousTab == from) {
            m_previousTab = to;
        } else if (from < m_previousTab && to >= m_previousTab) {
            --m_previousTab;
        } else if (from > m_previousTab && to <= m_previousTab) {
            ++m_previousTab;
        }
        updateCloseButtons();
    });
}

void Tabs::setRoom(int width)
{
    if (width != m_room) {
        m_room = width;
        // Qt only asks for the sizes again when something of a tab changes.
        setIconSize(iconSize() + QSize(1, 0));
        setIconSize(iconSize() - QSize(1, 0));
        updateGeometry();
    }
}

QColor Tabs::tabColor(int index) const
{
    const QVariantList data = tabData(index).toList();
    return data.size() >= 1 ? data[0].value<QColor>() : QColor();
}

void Tabs::setTabColor(int index, const QColor &color)
{
    if (index < 0 || index >= count()) {
        return;
    }
    const QColor surface = tabSurfaceColor(index);
    setTabData(index, QVariantList{color, surface});
    updateCloseButtons();
    update();
}

QColor Tabs::tabSurfaceColor(int index) const
{
    const QVariantList data = tabData(index).toList();
    return data.size() >= 2 ? data[1].value<QColor>() : QColor();
}

void Tabs::setTabSurfaceColor(int index, const QColor &color)
{
    if (index < 0 || index >= count()) {
        return;
    }
    const QColor custom = tabColor(index);
    setTabData(index, QVariantList{custom, color});
    updateCloseButtons();
    update();
}

void Tabs::setDropInsertIndex(int index)
{
    if (m_dropInsertIndex != index) {
        m_dropInsertIndex = index;
        update();
    }
}

void Tabs::clearDropIndicator()
{
    m_hoverTimer->stop();
    m_hoverSwitchIndex = -1;
    setDropInsertIndex(-1);
}

QPixmap Tabs::makeDragPreview(int index) const
{
    const int width = std::clamp(tabRect(index).width(), 140, 220);
    const QSize size(width, s_tabHeight);
    const qreal dpr = devicePixelRatioF();
    QPixmap pixmap(size * dpr);
    pixmap.setDevicePixelRatio(dpr);
    pixmap.fill(Qt::transparent);

    QPainter painter(&pixmap);
    painter.setRenderHint(QPainter::Antialiasing);

    const QColor custom = tabColor(index);
    const QColor surface = tabSurfaceColor(index);
    QColor bg = custom.isValid() ? custom : (surface.isValid() ? surface : KColorScheme(QPalette::Active, KColorScheme::View).background().color());
    bg.setAlphaF(0.92);
    const QColor ink = (custom.isValid() || surface.isValid()) ? Pane::contrastingInk(bg) : palette().color(QPalette::Active, QPalette::WindowText);

    const QRectF box(1, 1, size.width() - 2, size.height() - 2);
    painter.setBrush(bg);
    QColor border = ink;
    border.setAlphaF(0.25);
    painter.setPen(QPen(border, 1.0));
    painter.drawRoundedRect(box, 8, 8);

    QRect textRect = box.toRect().adjusted(12, 0, -12, 0);
    if (const QIcon icon = tabIcon(index); !icon.isNull()) {
        icon.paint(&painter, QRect(textRect.left(), textRect.center().y() - s_iconSize / 2, s_iconSize, s_iconSize));
        textRect.setLeft(textRect.left() + s_iconSize + s_iconGap);
    }
    painter.setPen(ink);
    const QString label = QString(tabText(index)).replace("&&"_L1, "&"_L1);
    painter.drawText(textRect,
                     Qt::AlignLeft | Qt::AlignVCenter | Qt::TextSingleLine,
                     painter.fontMetrics().elidedText(label, Qt::ElideRight, textRect.width()));
    painter.end();
    return pixmap;
}

QSize Tabs::tabSizeHint(int) const
{
    return {std::clamp(m_room / std::max(1, count()), s_narrowestTab, s_widestTab), s_tabHeight};
}

QSize Tabs::minimumTabSizeHint(int index) const
{
    return tabSizeHint(index);
}

QSize Tabs::sizeHint() const
{
    return {count() * tabSizeHint(0).width(), s_tabHeight};
}

QSize Tabs::minimumSizeHint() const
{
    return {s_narrowestTab, s_tabHeight};
}

void Tabs::initStyleOption(QStyleOptionTab *option, int tabIndex) const
{
    QTabBar::initStyleOption(option, tabIndex);
    const QColor custom = tabColor(tabIndex);
    const QColor surface = tabSurfaceColor(tabIndex);
    const bool nextColored = tabIndex + 1 < count() && tabColor(tabIndex + 1).isValid();
    option->palette.setColor(QPalette::LinkVisited, custom.isValid() ? custom : QColor(0, 0, 0, 0));
    option->palette.setColor(QPalette::Link, surface.isValid() ? surface : QColor(0, 0, 0, 0));
    option->palette.setColor(QPalette::ToolTipBase, nextColored ? QColor(Qt::black) : QColor(0, 0, 0, 0));
}

void Tabs::tabInserted(int index)
{
    QTabBar::tabInserted(index);
    // A widget does not take the style of the one it is in.
    for (const ButtonPosition side : {LeftSide, RightSide}) {
        if (QWidget *button = tabButton(index, side)) {
            button->setStyle(style());
        }
    }
    updateCloseButtons();
}

void Tabs::tabRemoved(int index)
{
    QTabBar::tabRemoved(index);
    updateCloseButtons();
}

void Tabs::updateCloseButtons()
{
    const QColor barBg = KColorScheme(QPalette::Active, KColorScheme::Window).background(KColorScheme::AlternateBackground).color();
    for (int i = 0; i < count(); ++i) {
        QWidget *button = tabButton(i, RightSide);
        if (!button) {
            continue;
        }
        const QColor custom = tabColor(i);
        const QColor surface = tabSurfaceColor(i);
        QColor ink;
        if (i == currentIndex()) {
            if (custom.isValid()) {
                ink = Pane::contrastingInk(custom);
            } else if (surface.isValid()) {
                ink = Pane::contrastingInk(surface);
            }
        } else if (custom.isValid()) {
            ink = Pane::contrastingInk(blendOver(custom, barBg, s_inactiveColorAlpha));
        }
        button->setProperty("tabInk", ink);
        button->update();
    }
}

void Tabs::paintEvent(QPaintEvent *event)
{
    QTabBar::paintEvent(event);
    if (m_dropInsertIndex >= 0 && count() > 0) {
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing);
        int x = 2;
        if (m_dropInsertIndex >= count()) {
            x = tabRect(count() - 1).right() - 2;
        } else {
            x = tabRect(m_dropInsertIndex).left() + 2;
        }
        const QColor accent = palette().color(QPalette::Active, QPalette::Highlight);
        painter.setPen(Qt::NoPen);
        painter.setBrush(accent);
        painter.drawRoundedRect(QRectF(x - 1.5, 4, 3, height() - 8), 1.5, 1.5);
    }
}

bool Tabs::isOnCloseButton(int index, const QPoint &pos) const
{
    if (QWidget *button = tabButton(index, RightSide)) {
        return button->geometry().contains(pos);
    }
    return false;
}

void Tabs::mousePressEvent(QMouseEvent *event)
{
    const QPoint pos = event->position().toPoint();
    m_middle = event->button() == Qt::MiddleButton ? tabAt(pos) : -1;
    m_dragPressed = false;
    if (event->button() == Qt::LeftButton) {
        const int hit = tabAt(pos);
        if (hit >= 0 && !isOnCloseButton(hit, pos)) {
            m_previousTab = currentIndex();
            m_dragPressed = true;
            m_dragStart = pos;
        }
    }
    QTabBar::mousePressEvent(event);
}

void Tabs::mouseMoveEvent(QMouseEvent *event)
{
    if (m_dragPressed && (event->buttons() & Qt::LeftButton)) {
        const QPoint pos = event->position().toPoint();
        if (pos.y() > height() + 10 || pos.y() < -20) {
            m_dragPressed = false;
            const int index = currentIndex();
            const int previous = m_previousTab;
            const QRect rect = tabRect(index);
            // Finish QTabBar's internal reorder drag before launching a full QDrag.
            QMouseEvent release(QEvent::MouseButtonRelease, event->position(), event->globalPosition(), Qt::LeftButton, Qt::NoButton, event->modifiers());
            QTabBar::mouseReleaseEvent(&release);
            if (index >= 0 && index < count()) {
                const QPoint hotSpot(std::clamp(pos.x() - rect.left(), 16, std::max(16, rect.width() - 16)), s_tabHeight / 2);
                Q_EMIT tabDragStarted(index, previous, hotSpot);
            }
            return;
        }
    }
    QTabBar::mouseMoveEvent(event);
}

void Tabs::mouseReleaseEvent(QMouseEvent *event)
{
    m_dragPressed = false;
    if (event->button() == Qt::MiddleButton && m_middle >= 0 && tabAt(event->position().toPoint()) == m_middle) {
        Q_EMIT tabCloseRequested(m_middle);
        return;
    }
    QTabBar::mouseReleaseEvent(event);
}

void Tabs::mouseDoubleClickEvent(QMouseEvent *event)
{
    if (event->button() == Qt::LeftButton) {
        const QPoint pos = event->position().toPoint();
        const int index = tabAt(pos);
        if (index >= 0 && !isOnCloseButton(index, pos)) {
            m_dragPressed = false;
            Q_EMIT renameRequested(index);
            event->accept();
            return;
        }
    }
    QTabBar::mouseDoubleClickEvent(event);
}

void Tabs::contextMenuEvent(QContextMenuEvent *event)
{
    if (const int index = tabAt(event->pos()); index >= 0) {
        Q_EMIT menuRequested(index, event->globalPos());
    }
}

int Tabs::dropSlotForX(int x) const
{
    for (int i = 0; i < count(); ++i) {
        if (x < tabRect(i).center().x()) {
            return i;
        }
    }
    return count();
}

void Tabs::dragEnterEvent(QDragEnterEvent *event)
{
    if (!event->mimeData()->hasFormat(QString::fromLatin1(DockDrag::mimeType))) {
        event->ignore();
        return;
    }
    DockDrag::instance().enterTarget(this);
    setDropInsertIndex(dropSlotForX(int(event->position().x())));
    event->acceptProposedAction();
}

void Tabs::dragMoveEvent(QDragMoveEvent *event)
{
    if (!event->mimeData()->hasFormat(QString::fromLatin1(DockDrag::mimeType))) {
        event->ignore();
        return;
    }
    const QPoint pos = event->position().toPoint();
    setDropInsertIndex(dropSlotForX(pos.x()));

    const int hovered = tabAt(pos);
    if (hovered >= 0 && hovered != currentIndex()) {
        if (hovered != m_hoverSwitchIndex) {
            m_hoverSwitchIndex = hovered;
            m_hoverTimer->start();
        }
    } else {
        m_hoverSwitchIndex = -1;
        m_hoverTimer->stop();
    }
    event->acceptProposedAction();
}

void Tabs::dragLeaveEvent(QDragLeaveEvent *)
{
    DockDrag::instance().leaveTarget(this);
    clearDropIndicator();
}

void Tabs::dropEvent(QDropEvent *event)
{
    DockDrag::instance().leaveTarget(this);
    const int slot = dropSlotForX(int(event->position().x()));
    clearDropIndicator();
    DockDrag::instance().markDropped();
    event->acceptProposedAction();
    Q_EMIT tabBarDropReceived(slot);
}

TitleBar::TitleBar(QMenu *menu, QWidget *parent)
    : QWidget(parent)
    , m_tabs(new Tabs(this))
{
    setFixedHeight(s_height);
    setAcceptDrops(true);
    auto *row = new QHBoxLayout(this);
    row->setContentsMargins(8, 0, 0, 0);
    row->setSpacing(0);
    row->addWidget(m_tabs, 0, Qt::AlignBottom);
    row->addSpacing(4);

    QToolButton *add = makeButton(u"list-add"_s, i18nc("@action:button", "New Tab"));
    connect(add, &QToolButton::clicked, this, &TitleBar::newTabRequested);
    row->addWidget(add);
    QToolButton *more = makeButton(u"arrow-down"_s, i18nc("@action:button", "More"));
    more->setMenu(menu);
    more->setPopupMode(QToolButton::InstantPopup);
    more->setStyleSheet(u"QToolButton::menu-indicator { image: none; }"_s);
    row->addWidget(more);
    row->addStretch(1);

    const std::pair<CaptionButton::Shape, QString> buttons[] = {
        {CaptionButton::Minimize, i18nc("@action:button window", "Minimize")},
        {CaptionButton::Maximize, i18nc("@action:button window", "Maximize")},
        {CaptionButton::Close, i18nc("@action:button window", "Close")},
    };
    for (const auto &[shape, name] : buttons) {
        auto *button = new CaptionButton(shape, name, this);
        row->addWidget(button);
        connect(button, &QAbstractButton::clicked, this, [this, shape] {
            if (shape == CaptionButton::Minimize) {
                window()->showMinimized();
            } else if (shape == CaptionButton::Close) {
                window()->close();
            } else {
                window()->isMaximized() ? window()->showNormal() : window()->showMaximized();
            }
        });
    }
    // Besides the buttons, a bit of empty bar always stays, to move the window.
    m_taken = 8 + 4 + 2 * add->width() + 3 * s_captionWidth + 48;

    connect(m_tabs, &QTabBar::tabMoved, this, &TitleBar::cancelRename);
}

Tabs *TitleBar::tabs() const
{
    return m_tabs;
}

void TitleBar::beginRename(int index, const QString &currentName, const QString &placeholder)
{
    if (index < 0 || index >= m_tabs->count()) {
        return;
    }
    cancelRename();

    if (!m_renameEdit) {
        m_renameEdit = new QLineEdit(this);
        m_renameEdit->installEventFilter(this);
        connect(m_renameEdit, &QLineEdit::returnPressed, this, [this] {
            finishRename(true);
        });
    }

    const QRect tabRect = m_tabs->tabRect(index);
    const QPoint topLeft = m_tabs->mapTo(this, tabRect.topLeft());
    const int maxRight = width() - 3 * s_captionWidth - 8;
    const int editWidth = std::clamp(tabRect.width() - 12, 160, std::max(160, maxRight - topLeft.x() - 6));
    const int x = std::clamp(topLeft.x() + 6, 8, std::max(8, maxRight - editWidth));
    const int editHeight = s_tabHeight - 10;
    const int y = topLeft.y() + (tabRect.height() - editHeight) / 2;

    m_renameIndex = index;
    m_renaming = true;
    m_renameEdit->setGeometry(x, y, editWidth, editHeight);
    m_renameEdit->setPlaceholderText(placeholder);
    m_renameEdit->setText(currentName);
    m_renameEdit->selectAll();
    m_renameEdit->show();
    m_renameEdit->raise();
    m_renameEdit->setFocus(Qt::OtherFocusReason);
}

void TitleBar::cancelRename()
{
    finishRename(false);
}

void TitleBar::finishRename(bool commit)
{
    if (!m_renaming) {
        return;
    }
    m_renaming = false;
    const int index = m_renameIndex;
    const QString text = m_renameEdit ? m_renameEdit->text() : QString();
    m_renameIndex = -1;
    if (m_renameEdit) {
        m_renameEdit->hide();
    }
    if (commit && index >= 0 && index < m_tabs->count()) {
        Q_EMIT renameCommitted(index, text);
    }
    Q_EMIT renameFinished();
}

bool TitleBar::eventFilter(QObject *watched, QEvent *event)
{
    if (watched == m_renameEdit && m_renaming) {
        if (event->type() == QEvent::KeyPress) {
            if (static_cast<QKeyEvent *>(event)->key() == Qt::Key_Escape) {
                finishRename(false);
                return true;
            }
        } else if (event->type() == QEvent::FocusOut) {
            finishRename(true);
        }
    }
    return QWidget::eventFilter(watched, event);
}

QToolButton *TitleBar::makeButton(const QString &icon, const QString &name)
{
    auto *button = new QToolButton(this);
    button->setIcon(QIcon::fromTheme(icon));
    button->setAutoRaise(true);
    button->setToolTip(name);
    button->setAccessibleName(name);
    button->setFixedSize(34, 32);
    button->setFocusPolicy(Qt::NoFocus);
    return button;
}

void TitleBar::resizeEvent(QResizeEvent *event)
{
    QWidget::resizeEvent(event);
    m_tabs->setRoom(width() - m_taken);
    if (m_renaming) {
        cancelRename();
    }
}

void TitleBar::mousePressEvent(QMouseEvent *event)
{
    m_held = event->button() == Qt::LeftButton;
    m_pressed = event->position().toPoint();
}

void TitleBar::mouseMoveEvent(QMouseEvent *event)
{
    // Not when pressing: the system would keep the mouse, and there would be no double click.
    if (m_held && (event->position().toPoint() - m_pressed).manhattanLength() >= QApplication::startDragDistance()) {
        m_held = false;
        window()->windowHandle()->startSystemMove();
    }
}

void TitleBar::mouseReleaseEvent(QMouseEvent *)
{
    m_held = false;
}

void TitleBar::mouseDoubleClickEvent(QMouseEvent *event)
{
    if (event->button() == Qt::LeftButton) {
        window()->isMaximized() ? window()->showNormal() : window()->showMaximized();
    }
}

void TitleBar::dragEnterEvent(QDragEnterEvent *event)
{
    if (!event->mimeData()->hasFormat(QString::fromLatin1(DockDrag::mimeType))) {
        event->ignore();
        return;
    }
    DockDrag::instance().enterTarget(this);
    m_tabs->setDropInsertIndex(m_tabs->count());
    event->acceptProposedAction();
}

void TitleBar::dragMoveEvent(QDragMoveEvent *event)
{
    if (!event->mimeData()->hasFormat(QString::fromLatin1(DockDrag::mimeType))) {
        event->ignore();
        return;
    }
    m_tabs->setDropInsertIndex(m_tabs->count());
    event->acceptProposedAction();
}

void TitleBar::dragLeaveEvent(QDragLeaveEvent *)
{
    DockDrag::instance().leaveTarget(this);
    m_tabs->clearDropIndicator();
}

void TitleBar::dropEvent(QDropEvent *event)
{
    DockDrag::instance().leaveTarget(this);
    m_tabs->clearDropIndicator();
    DockDrag::instance().markDropped();
    event->acceptProposedAction();
    Q_EMIT m_tabs->tabBarDropReceived(m_tabs->count());
}
