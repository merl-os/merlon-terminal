#include "titlebar.h"
#include "frame.h"

#include <KColorScheme>
#include <KLocalizedString>
#include <QApplication>
#include <QHBoxLayout>
#include <QMenu>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QProxyStyle>
#include <QStyleOptionTab>
#include <QWindow>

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
constexpr QColor s_closeHovered(0xC4, 0x2B, 0x1C);
constexpr QColor s_closePressed(0xB4, 0x27, 0x1A);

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
        QColor ink = option->palette.color(QPalette::Active, QPalette::WindowText);
        if (option->state & State_MouseOver) {
            QColor fill = ink;
            fill.setAlphaF(option->state & State_Sunken ? 0.035 : 0.06);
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
    static void drawShape(const QStyleOptionTab &tab, QPainter *painter)
    {
        const QRectF body = TabStyle::body(&tab);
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
            painter->fillPath(shape, KColorScheme(QPalette::Active, KColorScheme::View).background());
            return;
        }
        if (tab.state & State_MouseOver) {
            ink.setAlphaF(0.06);
            QPainterPath shape;
            shape.addRoundedRect(body.adjusted(0, 2, 0, -5), 6, 6);
            painter->fillPath(shape, ink);
            return;
        }
        // Between two that are closed, a line.
        const bool last = tab.position == QStyleOptionTab::End || tab.position == QStyleOptionTab::OnlyOneTab;
        if (!last && tab.selectedPosition != QStyleOptionTab::NextIsSelected) {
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
        QColor ink = tab.palette.color(QPalette::Active, QPalette::WindowText);
        if (!(tab.state & State_Selected)) {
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

void Tabs::tabInserted(int index)
{
    QTabBar::tabInserted(index);
    // A widget does not take the style of the one it is in.
    for (const ButtonPosition side : {LeftSide, RightSide}) {
        if (QWidget *button = tabButton(index, side)) {
            button->setStyle(style());
        }
    }
}

void Tabs::mousePressEvent(QMouseEvent *event)
{
    m_middle = event->button() == Qt::MiddleButton ? tabAt(event->position().toPoint()) : -1;
    QTabBar::mousePressEvent(event);
}

void Tabs::mouseReleaseEvent(QMouseEvent *event)
{
    if (event->button() == Qt::MiddleButton && m_middle >= 0 && tabAt(event->position().toPoint()) == m_middle) {
        Q_EMIT tabCloseRequested(m_middle);
        return;
    }
    QTabBar::mouseReleaseEvent(event);
}

void Tabs::contextMenuEvent(QContextMenuEvent *event)
{
    if (const int index = tabAt(event->pos()); index >= 0) {
        Q_EMIT menuRequested(index, event->globalPos());
    }
}

TitleBar::TitleBar(QMenu *menu, QWidget *parent)
    : QWidget(parent)
    , m_tabs(new Tabs(this))
{
    setFixedHeight(s_height);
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
}

Tabs *TitleBar::tabs() const
{
    return m_tabs;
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
