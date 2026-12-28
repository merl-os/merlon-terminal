#pragma once

#include <QObject>
#include <QWidget>

#include <memory>

class KWindowShadow;

/**
 * What a window without decoration has to do by itself: round corners, edges that resize it, and a shadow
 * that is the same as that of the Merlon decoration.
 */
class Frame : public QObject
{
    Q_OBJECT
public:
    explicit Frame(QWidget *window);
    ~Frame() override;

    /** How round its corners are: nothing when it takes the whole screen. */
    static qreal radius(const QWidget *window);
    bool eventFilter(QObject *watched, QEvent *event) override;

private:
    void updateShadow();
    void placeEdges();

    QWidget *m_window;
    QList<QWidget *> m_edges;
    std::unique_ptr<KWindowShadow> m_shadow;
};
