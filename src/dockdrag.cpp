#include "dockdrag.h"
#include "page.h"
#include "pane.h"
#include "window.h"

#include <QApplication>
#include <QDrag>
#include <QKeyEvent>
#include <QMimeData>
#include <QWidget>

DockDrag &DockDrag::instance()
{
    static DockDrag drag;
    return drag;
}

bool DockDrag::isActive() const
{
    return m_active;
}

const DragPayload &DockDrag::payload() const
{
    return m_payload;
}

void DockDrag::enterTarget(const QWidget *target)
{
    if (m_active && target) {
        m_enteredTargets.insert(target);
    }
}

void DockDrag::leaveTarget(const QWidget *target)
{
    m_enteredTargets.remove(target);
}

void DockDrag::markDropped()
{
    m_dropped = true;
}

DockDrag::Outcome DockDrag::run(QWidget *source, const DragPayload &payload, const QPixmap &preview, const QPoint &hotSpot)
{
    if (m_active || !source) {
        return Outcome::Cancelled;
    }

    m_payload = payload;
    m_enteredTargets.clear();
    m_active = true;
    m_dropped = false;
    m_cancelled = false;

    qApp->installEventFilter(this);
    Q_EMIT started();

    auto *mime = new QMimeData;
    mime->setData(QString::fromLatin1(mimeType), QByteArrayLiteral("1"));
    auto *drag = new QDrag(source);
    drag->setMimeData(mime);
    if (!preview.isNull()) {
        drag->setPixmap(preview);
        drag->setHotSpot(hotSpot);
    }
    drag->exec(Qt::MoveAction);

    qApp->removeEventFilter(this);
    m_active = false;
    Q_EMIT finished();

    Outcome outcome = Outcome::Cancelled;
    if (m_dropped) {
        outcome = Outcome::Dropped;
    } else if (!m_cancelled && m_enteredTargets.isEmpty()) {
        outcome = Outcome::DetachedOutside;
    }

    m_enteredTargets.clear();
    m_payload = {};
    return outcome;
}

bool DockDrag::eventFilter(QObject *watched, QEvent *event)
{
    if (m_active && event->type() == QEvent::KeyPress) {
        if (static_cast<QKeyEvent *>(event)->key() == Qt::Key_Escape) {
            m_cancelled = true;
        }
    }
    return QObject::eventFilter(watched, event);
}
