#pragma once

#include "command.h"

#include <QColor>
#include <QIcon>
#include <QPointer>
#include <QWidget>

class KXMLGUIClient;
class QAction;
class QKeyEvent;
class QMenu;
class TerminalInterface;
namespace KParts
{
class ReadOnlyPart;
}

/** A colour scheme of Konsole that can be applied to a pane or a tab. */
struct ColorScheme {
    QString id;
    QString name;
    QColor background;
    QColor foreground;
    QColor accent;
};

class PaneHeader;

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

    /** Every colour scheme installed for Konsole, built-in and local. */
    static QList<ColorScheme> colorSchemes();
    static ColorScheme findColorScheme(const QString &id);
    static QIcon colorSchemeIcon(const ColorScheme &scheme);
    static QColor contrastingInk(const QColor &background);

    /** Empty when following the profile or system theme. */
    QString colorScheme() const;
    bool followsTheme() const;
    /** The background of the explicitly chosen colour scheme, or invalid when using the default. */
    QColor backgroundColor() const;
    void setColorScheme(const QString &id);
    void resetTheme();

    /** Updates the window actions after moving this pane to another window. */
    void setWindowActions(const QList<QAction *> &actions);
    /** Shows the slim header bar when a tab is split into several panes. */
    void setShowHeader(bool show);
    bool headerVisible() const;
    void setActive(bool active);
    void setCanDetach(bool toTab, bool toWindow);

    void find();
    void showSettings();
    void sendText(const QString &text);

Q_SIGNALS:
    void titleChanged();
    void themeChanged();
    /** The shell has ended. */
    void finished();
    void detachToTabRequested();
    void detachToWindowRequested();
    void closeRequested();
    void menuRequested(const QPoint &globalPos);
    void dragRequested(const QPoint &hotSpot);

private Q_SLOTS:
    void leaveShortcut(QKeyEvent *event, bool &terminal);

private:
    void followTheme();
    QList<KXMLGUIClient *> clients() const;
    void leaveOurKeys();
    void useOurPanes();
    void setupContextMenu();
    void populateThemeMenu(QMenu *menu);

    QPointer<KParts::ReadOnlyPart> m_part;
    TerminalInterface *m_terminal = nullptr;
    QList<QPointer<QAction>> m_actions;
    QString m_title;
    QString m_colorScheme;
    QColor m_backgroundColor;
    bool m_followsTheme = false;

    PaneHeader *m_header = nullptr;
    QAction *m_themeAction = nullptr;
    QAction *m_detachTabAction = nullptr;
    QAction *m_detachWindowAction = nullptr;
    QAction *m_closePaneAction = nullptr;
};
