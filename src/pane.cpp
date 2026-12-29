#include "pane.h"

#include <KActionCollection>
#include <KConfigGroup>
#include <KLocalizedString>
#include <KParts/ReadOnlyPart>
#include <KPluginFactory>
#include <KSandbox>
#include <KSharedConfig>
#include <QAction>
#include <QDir>
#include <QGuiApplication>
#include <QKeyEvent>
#include <QLabel>
#include <QProcess>
#include <QStyleHints>
#include <QVBoxLayout>
#include <algorithm>
#include <kde_terminal_interface.h>

using namespace Qt::StringLiterals;

namespace
{
bool folderExists(const QString &folder)
{
    if (folder.isEmpty()) {
        return false;
    }
    if (!KSandbox::isFlatpak()) {
        return QDir(folder).exists();
    }
    // The shell is one of the host, and from the sandbox most of its folders cannot be seen.
    QProcess test;
    test.setProgram(u"test"_s);
    test.setArguments({u"-d"_s, folder});
    KSandbox::startHostProcess(test);
    return test.waitForFinished() && test.exitStatus() == QProcess::NormalExit && test.exitCode() == 0;
}
}

Pane::Pane(const Command &command, const QList<QAction *> &actions, QWidget *parent)
    : QWidget(parent)
    , m_actions(actions)
    , m_title(i18nc("@title:tab until the shell says its name", "Terminal"))
{
    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins({});
    const QString folder = folderExists(command.folder) ? QDir(command.folder).absolutePath() : QDir::homePath();
    // A program runs where we were when its session was made: startProgram() does not ask for a folder.
    const QString before = QDir::currentPath();
    QDir::setCurrent(folder);
    const auto engine = KPluginFactory::instantiatePlugin<KParts::ReadOnlyPart>(KPluginMetaData(u"kf6/parts/konsolepart"_s), this);
    QDir::setCurrent(before);
    m_part = engine.plugin;
    m_terminal = qobject_cast<TerminalInterface *>(m_part);
    if (!m_terminal) {
        auto *problem = new QLabel(i18nc("@info", "The terminal needs Konsole, which is not installed."), this);
        problem->setAlignment(Qt::AlignCenter);
        layout->addWidget(problem);
        return;
    }
    layout->addWidget(m_part->widget());
    setFocusProxy(m_part->widget());

    connect(m_part, &KParts::Part::setWindowCaption, this, [this](const QString &title) {
        m_title = title;
        Q_EMIT titleChanged();
    });
    // The component deletes itself when its shell ends.
    connect(m_part, &QObject::destroyed, this, &Pane::finished);
    // By default it keeps every key, also those of our actions.
    connect(m_part, SIGNAL(overrideShortcut(QKeyEvent *, bool &)), this, SLOT(leaveShortcut(QKeyEvent *, bool &)));

    leaveOurKeys();
    useOurPanes();

    if (!command.profile.isEmpty()) {
        m_terminal->setCurrentProfile(command.profile);
    } else {
        // Konsole changes from one profile to another with the theme, but its component only looks when it starts.
        const auto config = KSharedConfig::openConfig(u"konsolerc"_s);
        m_followsTheme = config->group(u"LightDarkTheme"_s).readEntry("SyncProfileWithSystemTheme", false);
        connect(QGuiApplication::styleHints(), &QStyleHints::colorSchemeChanged, this, &Pane::followTheme);
    }

    if (command.program.isEmpty()) {
        m_terminal->showShellInDir(folder);
    } else {
        QStringList program = command.program;
        if (KSandbox::isFlatpak()) {
            // The folder where we are is one of the sandbox: it is the host that has to change to it.
            program = QStringList{u"env"_s, u"-C"_s, folder} + program;
        }
        // As in C, the arguments start with the name of the program.
        m_terminal->startProgram(program.first(), program);
    }
}

Pane::~Pane()
{
    if (m_part) {
        m_part->disconnect(this);
        delete m_part;
    }
}

bool Pane::isValid() const
{
    return m_part && m_terminal;
}

QString Pane::title() const
{
    return m_title;
}

QString Pane::folder() const
{
    return isValid() ? m_terminal->currentWorkingDirectory() : QString();
}

QString Pane::runningProgram() const
{
    return isValid() && m_terminal->foregroundProcessId() > 0 ? m_terminal->foregroundProcessName() : QString();
}

QStringList Pane::profiles() const
{
    return isValid() ? m_terminal->availableProfiles() : QStringList();
}

QString Pane::profile() const
{
    return isValid() ? m_terminal->currentProfileName() : QString();
}

void Pane::setProfile(const QString &name)
{
    if (isValid()) {
        m_terminal->setCurrentProfile(name);
        m_followsTheme = false;
    }
}

void Pane::followTheme()
{
    if (!m_followsTheme || !isValid()) {
        return;
    }
    const bool dark = QGuiApplication::styleHints()->colorScheme() == Qt::ColorScheme::Dark;
    const auto config = KSharedConfig::openConfig(u"konsolerc"_s);
    const QString name = config->group(u"LightDarkTheme"_s).readEntry(dark ? "DarkThemeProfile" : "LightThemeProfile", QString());
    if (m_terminal->availableProfiles().contains(name)) {
        m_terminal->setCurrentProfile(name);
    }
}

QList<KXMLGUIClient *> Pane::clients() const
{
    // What is about the terminal, such as the search, belongs to another client inside the component.
    return isValid() ? QList<KXMLGUIClient *>{m_part} + m_part->childClients() : QList<KXMLGUIClient *>{};
}

void Pane::leaveOurKeys()
{
    // With the same keys in two places, Qt does neither.
    for (const KXMLGUIClient *client : clients()) {
        for (QAction *action : client->actionCollection()->actions()) {
            QList<QKeySequence> keys = action->shortcuts();
            const auto taken = keys.removeIf([this](const QKeySequence &key) {
                return std::ranges::any_of(m_actions, [&key](const QAction *ours) {
                    return ours->shortcuts().contains(key);
                });
            });
            if (taken) {
                // By default too: it goes back to those when it makes its menu.
                client->actionCollection()->setDefaultShortcuts(action, keys);
            }
        }
    }
}

void Pane::useOurPanes()
{
    // Its menu can split the component itself, but then we would not know what is running in there.
    const std::pair<QString, QString> same[] = {{u"split-view-left-right"_s, u"split-right"_s}, {u"split-view-top-bottom"_s, u"split-down"_s}};
    for (const auto &[theirs, name] : same) {
        const auto ours = std::ranges::find(m_actions, name, &QObject::objectName);
        for (const KXMLGUIClient *client : clients()) {
            if (QAction *action = client->actionCollection()->action(theirs); action && ours != m_actions.cend()) {
                action->disconnect(SIGNAL(triggered(bool)));
                connect(action, &QAction::triggered, *ours, &QAction::trigger);
            }
        }
    }
}

void Pane::find()
{
    for (const KXMLGUIClient *client : clients()) {
        if (QAction *action = client->actionCollection()->action(u"edit_find"_s)) {
            action->trigger();
            return;
        }
    }
}

void Pane::showSettings()
{
    if (isValid()) {
        QMetaObject::invokeMethod(m_part, "showManageProfilesDialog", Q_ARG(QWidget *, window()));
    }
}

void Pane::sendText(const QString &text)
{
    if (isValid()) {
        m_terminal->sendInput(text);
    }
}

void Pane::leaveShortcut(QKeyEvent *event, bool &terminal)
{
    const QKeySequence pressed(event->keyCombination());
    for (const QAction *action : std::as_const(m_actions)) {
        if (action->isEnabled() && action->shortcuts().contains(pressed)) {
            terminal = false;
            return;
        }
    }
}
