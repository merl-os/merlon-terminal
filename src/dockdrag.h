#pragma once

#include "page.h"
#include "pane.h"
#include "window.h"

#include <QObject>
#include <QPixmap>
#include <QPoint>
#include <QPointer>
#include <QSet>

class QWidget;

/** What is being dragged: either a whole tab (sourcePane == nullptr) or a single split pane. */
struct DragPayload {
    QPointer<Window> sourceWindow;
    QPointer<Page> sourcePage;
    QPointer<Pane> sourcePane;
};

/** Coordinates in-process drag-and-drop of tabs and split panes across all open windows. */
class DockDrag : public QObject
{
    Q_OBJECT
public:
    enum class Outcome {
        Dropped,
        DetachedOutside,
        Cancelled,
    };

    static DockDrag &instance();
    static constexpr const char *mimeType = "application/x-merlonterminal-dock";

    bool isActive() const;
    const DragPayload &payload() const;

    void enterTarget(const QWidget *target);
    void leaveTarget(const QWidget *target);
    void markDropped();

    Outcome run(QWidget *source, const DragPayload &payload, const QPixmap &preview, const QPoint &hotSpot);

Q_SIGNALS:
    void started();
    void finished();

protected:
    bool eventFilter(QObject *watched, QEvent *event) override;

private:
    DockDrag() = default;

    DragPayload m_payload;
    QSet<const QWidget *> m_enteredTargets;
    bool m_active = false;
    bool m_dropped = false;
    bool m_cancelled = false;
};
