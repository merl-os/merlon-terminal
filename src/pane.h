#pragma once

#include "command.h"

#include <QPointer>
#include <QWidget>

class KXMLGUIClient;
class QKeyEvent;
class TerminalInterface;
namespace KParts
{
class ReadOnlyPart;
}

/** A terminal: the engine of Konsole, which it offers to other programs as a component. */
class Pane : public QWidget
{
    Q_OBJECT
public:
    explicit Pane(const Command &command, const QList<QAction *> &actions, QWidget *parent = nullptr);
    ~Pane() override;

    /** False if Konsole is not installed. */
    bool isValid() const;
    QString title() const;
    QString folder() const;
    /** The program that would be lost when closing it, or nothing if it is waiting for a command. */
    QString runningProgram() const;
    QStringList profiles() const;
    QString profile() const;
    void setProfile(const QString &name);
    void find();
    void showSettings();
    void sendText(const QString &text);

Q_SIGNALS:
    void titleChanged();
    /** The shell has ended. */
    void finished();

private Q_SLOTS:
    void leaveShortcut(QKeyEvent *event, bool &terminal);

private:
    void followTheme();
    QList<KXMLGUIClient *> clients() const;
    void leaveOurKeys();
    void useOurPanes();

    QPointer<KParts::ReadOnlyPart> m_part;
    TerminalInterface *m_terminal = nullptr;
    QList<QAction *> m_actions;
    QString m_title;
    bool m_followsTheme = false;
};
