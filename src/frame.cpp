#include "frame.h"

#include <KWindowShadow>
#include <QEvent>
#include <QImage>
#include <QMargins>
#include <QMouseEvent>
#include <QPainter>
#include <QWindow>

#include <cmath>

namespace
{
constexpr qreal s_radius = 8;
constexpr int s_edge = 5; // how much of the side takes the mouse
constexpr int s_corner = 12;

/** A see-through strip on a side of the window. */
class Edge : public QWidget
{
public:
    Edge(Qt::Edges sides, QWidget *window)
        : QWidget(window)
        , m_sides(sides)
    {
        const bool diagonal = sides == (Qt::TopEdge | Qt::LeftEdge) || sides == (Qt::BottomEdge | Qt::RightEdge);
        if (sides == Qt::LeftEdge || sides == Qt::RightEdge) {
            setCursor(Qt::SizeHorCursor);
        } else if (sides == Qt::TopEdge || sides == Qt::BottomEdge) {
            setCursor(Qt::SizeVerCursor);
        } else {
            setCursor(diagonal ? Qt::SizeFDiagCursor : Qt::SizeBDiagCursor);
        }
    }

    void place(const QSize &window)
    {
        QRect all(QPoint(), window);
        if (m_sides.testAnyFlags(Qt::LeftEdge | Qt::RightEdge) && m_sides.testAnyFlags(Qt::TopEdge | Qt::BottomEdge)) {
            setGeometry(m_sides & Qt::LeftEdge ? 0 : window.width() - s_corner, m_sides & Qt::TopEdge ? 0 : window.height() - s_corner, s_corner, s_corner);
            // Only the angle, so that it does not cover the close button.
            setMask(QRegion(rect())
                    - (m_sides & Qt::LeftEdge ? QRect(s_edge, m_sides & Qt::TopEdge ? s_edge : 0, s_corner, s_corner - s_edge)
                                              : QRect(0, m_sides & Qt::TopEdge ? s_edge : 0, s_corner - s_edge, s_corner - s_edge)));
        } else if (m_sides & (Qt::LeftEdge | Qt::RightEdge)) {
            setGeometry(m_sides & Qt::LeftEdge ? 0 : all.width() - s_edge, s_corner, s_edge, all.height() - 2 * s_corner);
        } else {
            setGeometry(s_corner, m_sides & Qt::TopEdge ? 0 : all.height() - s_edge, all.width() - 2 * s_corner, s_edge);
        }
        raise();
    }

protected:
    void mousePressEvent(QMouseEvent *event) override
    {
        if (event->button() == Qt::LeftButton) {
            window()->windowHandle()->startSystemResize(m_sides);
        }
    }

private:
    Qt::Edges m_sides;
};

struct Tiles {
    // Clockwise, from the top left corner.
    std::array<KWindowShadowTile::Ptr, 8> tiles;
    QMargins padding;
};

/** Soft shadow, a bit lower than the window: the figures are those of the decoration. */
Tiles makeTiles(bool active)
{
    const int reach = active ? 40 : 24;
    const int drop = active ? 10 : 5;
    const double strength = active ? 0.34 : 0.20;
    const int half = reach + int(s_radius) + drop;
    const int size = 2 * half + 1;
    const double inner = half - reach; // half of the side of the window that the picture stands for

    // Distance from a point to the window's outline: negative inside.
    const auto distance = [inner](double x, double y) {
        const double dx = std::abs(x) - inner + s_radius;
        const double dy = std::abs(y) - inner + s_radius;
        return std::hypot(std::max(dx, 0.0), std::max(dy, 0.0)) + std::min(std::max(dx, dy), 0.0) - s_radius;
    };
    QImage image(size, size, QImage::Format_ARGB32_Premultiplied);
    for (int y = 0; y < size; ++y) {
        const auto line = reinterpret_cast<QRgb *>(image.scanLine(y));
        for (int x = 0; x < size; ++x) {
            const double away = std::clamp(distance(x - half, y - half) / reach, 0.0, 1.0);
            line[x] = qRgba(0, 0, 0, int(255 * strength * std::pow(1 - away, 2.6)));
        }
    }
    // Nothing under the window itself, whose corners are see-through. It is higher than its shadow.
    QPainter painter(&image);
    painter.setRenderHint(QPainter::Antialiasing);
    painter.setCompositionMode(QPainter::CompositionMode_DestinationOut);
    painter.setBrush(Qt::black);
    painter.setPen(Qt::NoPen);
    painter.drawRoundedRect(QRectF(reach, reach - drop, 2 * inner + 1, 2 * inner + 1), s_radius, s_radius);
    painter.end();

    // The middle row and column are the ones that are stretched along the sides.
    const int top = half - drop;
    const int bottom = size - top - 1;
    const auto tile = [&image](int x, int y, int width, int height) {
        auto result = KWindowShadowTile::Ptr::create();
        result->setImage(image.copy(x, y, width, height));
        return result;
    };
    Tiles result;
    result.padding = QMargins(reach, reach - drop, reach, reach + drop);
    result.tiles = {
        tile(0, 0, half, top),
        tile(half, 0, 1, top),
        tile(half + 1, 0, half, top),
        tile(half + 1, top, half, 1),
        tile(half + 1, top + 1, half, bottom),
        tile(half, top + 1, 1, bottom),
        tile(0, top + 1, half, bottom),
        tile(0, top, half, 1),
    };
    return result;
}
}

Frame::Frame(QWidget *window)
    : QObject(window)
    , m_window(window)
{
    window->setWindowFlags(Qt::Window | Qt::FramelessWindowHint);
    window->setAttribute(Qt::WA_TranslucentBackground);
    window->installEventFilter(this);
    for (const Qt::Edges sides : {Qt::Edges(Qt::LeftEdge),
                                  Qt::Edges(Qt::RightEdge),
                                  Qt::Edges(Qt::TopEdge),
                                  Qt::Edges(Qt::BottomEdge),
                                  Qt::TopEdge | Qt::LeftEdge,
                                  Qt::TopEdge | Qt::RightEdge,
                                  Qt::BottomEdge | Qt::LeftEdge,
                                  Qt::BottomEdge | Qt::RightEdge}) {
        m_edges.append(new Edge(sides, window));
    }
}

Frame::~Frame() = default;

qreal Frame::radius(const QWidget *window)
{
    return window->isMaximized() || window->isFullScreen() ? 0 : s_radius;
}

void Frame::placeEdges()
{
    for (QWidget *edge : std::as_const(m_edges)) {
        edge->setVisible(radius(m_window) > 0);
        static_cast<Edge *>(edge)->place(m_window->size());
    }
}

void Frame::updateShadow()
{
    if (!m_window->isVisible() || !m_window->windowHandle() || radius(m_window) == 0) {
        m_shadow.reset();
        return;
    }
    static const Tiles inactive = makeTiles(false);
    static const Tiles active = makeTiles(true);
    const Tiles &tiles = m_window->isActiveWindow() ? active : inactive;
    auto shadow = std::make_unique<KWindowShadow>();
    shadow->setPadding(tiles.padding);
    shadow->setTopLeftTile(tiles.tiles[0]);
    shadow->setTopTile(tiles.tiles[1]);
    shadow->setTopRightTile(tiles.tiles[2]);
    shadow->setRightTile(tiles.tiles[3]);
    shadow->setBottomRightTile(tiles.tiles[4]);
    shadow->setBottomTile(tiles.tiles[5]);
    shadow->setBottomLeftTile(tiles.tiles[6]);
    shadow->setLeftTile(tiles.tiles[7]);
    shadow->setWindow(m_window->windowHandle());
    // The old one goes first: when it is destroyed it takes the window's shadow with it.
    m_shadow.reset();
    if (shadow->create()) {
        m_shadow = std::move(shadow);
        m_window->update();
    }
}

bool Frame::eventFilter(QObject *watched, QEvent *event)
{
    switch (event->type()) {
    case QEvent::Show:
    case QEvent::Resize:
    case QEvent::WindowStateChange:
        placeEdges();
        if (!m_shadow || event->type() == QEvent::WindowStateChange) {
            // After the event: the window is not there yet for the compositor.
            QMetaObject::invokeMethod(this, &Frame::updateShadow, Qt::QueuedConnection);
        }
        break;
    case QEvent::ActivationChange:
        updateShadow();
        break;
    case QEvent::Hide:
        m_shadow.reset();
        break;
    default:
        break;
    }
    return QObject::eventFilter(watched, event);
}
