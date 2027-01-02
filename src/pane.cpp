#include "pane.h"

#include <KActionCollection>
#include <KColorScheme>
#include <KConfigGroup>
#include <KLocalizedString>
#include <KParts/ReadOnlyPart>
#include <KPluginFactory>
#include <KSandbox>
#include <KSharedConfig>
#include <QAbstractButton>
#include <QAction>
#include <QActionGroup>
#include <QApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QGuiApplication>
#include <QHBoxLayout>
#include <QKeyEvent>
#include <QLabel>
#include <QLocale>
#include <QMap>
#include <QMenu>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QPixmap>
#include <QProcess>
#include <QStandardPaths>
#include <QStyleHints>
#include <QTextStream>
#include <QVBoxLayout>
#include <algorithm>
#include <cmath>
#include <cstring>
#include <dlfcn.h>
#include <kde_terminal_interface.h>
#include <link.h>

using namespace Qt::StringLiterals;

namespace
{
constexpr int s_headerHeight = 26;
constexpr int s_headerButtonSize = 22;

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

QColor parseColorValue(const QString &raw)
{
    const QString trimmed = raw.trimmed();
    if (trimmed.isEmpty()) {
        return {};
    }
    if (trimmed.startsWith(u'#')) {
        return QColor(trimmed);
    }
    const QStringList parts = trimmed.split(u',');
    if (parts.size() >= 3) {
        bool okR = false;
        bool okG = false;
        bool okB = false;
        const int r = parts[0].trimmed().toInt(&okR);
        const int g = parts[1].trimmed().toInt(&okG);
        const int b = parts[2].trimmed().toInt(&okB);
        if (okR && okG && okB) {
            return QColor(r, g, b);
        }
    }
    return QColor(trimmed);
}

ColorScheme parseColorSchemeFile(const QString &path, const QString &id)
{
    ColorScheme scheme;
    scheme.id = id;
    scheme.name = id;

    QFile file(path);
    if (!file.open(QIODevice::ReadOnly | QIODevice::Text)) {
        return scheme;
    }

    const QString localeFull = QLocale().name();
    const QString localeLang = localeFull.section(u'_', 0, 0);
    QString descDefault;
    QString descLang;
    QString descFull;

    QString group;
    QTextStream in(&file);
    while (!in.atEnd()) {
        const QString line = in.readLine().trimmed();
        if (line.isEmpty() || line.startsWith(u'#')) {
            continue;
        }
        if (line.startsWith(u'[') && line.endsWith(u']')) {
            group = line.mid(1, line.size() - 2);
            continue;
        }
        const qsizetype eq = line.indexOf(u'=');
        if (eq <= 0) {
            continue;
        }
        const QString key = line.left(eq).trimmed();
        const QString value = line.mid(eq + 1).trimmed();
        if (group == "General"_L1) {
            if (key == "Description"_L1) {
                descDefault = value;
            } else if (key == u"Description[%1]"_s.arg(localeLang)) {
                descLang = value;
            } else if (key == u"Description[%1]"_s.arg(localeFull)) {
                descFull = value;
            }
        } else if (group == "Background"_L1 && key == "Color"_L1) {
            scheme.background = parseColorValue(value);
        } else if (group == "Foreground"_L1 && key == "Color"_L1) {
            scheme.foreground = parseColorValue(value);
        } else if (group == "Color4"_L1 && key == "Color"_L1) {
            scheme.accent = parseColorValue(value);
        } else if (group == "Color2"_L1 && key == "Color"_L1 && !scheme.accent.isValid()) {
            scheme.accent = parseColorValue(value);
        }
    }

    if (!descFull.isEmpty()) {
        scheme.name = descFull;
    } else if (!descLang.isEmpty()) {
        scheme.name = descLang;
    } else if (!descDefault.isEmpty()) {
        scheme.name = descDefault;
    }
    return scheme;
}

QString profileColorSchemeName(const QString &profileName)
{
    if (profileName.isEmpty()) {
        return {};
    }
    const QStringList dirs = QStandardPaths::locateAll(QStandardPaths::GenericDataLocation, u"konsole"_s, QStandardPaths::LocateDirectory);
    for (const QString &dirPath : dirs) {
        const QFileInfoList files = QDir(dirPath).entryInfoList({u"*.profile"_s}, QDir::Files);
        for (const QFileInfo &info : files) {
            QFile file(info.absoluteFilePath());
            if (!file.open(QIODevice::ReadOnly | QIODevice::Text)) {
                continue;
            }
            QString group;
            QString name;
            QString colorScheme;
            QTextStream in(&file);
            while (!in.atEnd()) {
                const QString line = in.readLine().trimmed();
                if (line.startsWith(u'[') && line.endsWith(u']')) {
                    group = line.mid(1, line.size() - 2);
                } else if (const qsizetype eq = line.indexOf(u'='); eq > 0) {
                    const QString key = line.left(eq).trimmed();
                    const QString value = line.mid(eq + 1).trimmed();
                    if (group == "General"_L1 && key == "Name"_L1) {
                        name = value;
                    } else if (group == "Appearance"_L1 && key == "ColorScheme"_L1) {
                        colorScheme = value;
                    }
                }
            }
            if (name == profileName || info.completeBaseName() == profileName) {
                return colorScheme;
            }
        }
    }
    return {};
}

// Konsole::Part::changeSessionSettings() sends OSC 50 to the shell's stdin instead of the emulator, which
// fails (and rings the bell) under shells and full-screen programs. Reaching the session via the already
// loaded libkonsoleprivate lets us apply any colour scheme cleanly to this pane only, without touching stdin
// or creating temporary profile files.
bool applySessionColorScheme(KParts::ReadOnlyPart *part, const QString &scheme)
{
    if (!part || !part->widget() || scheme.isEmpty()) {
        return false;
    }
    QWidget *display = nullptr;
    const QList<QWidget *> widgets = part->widget()->findChildren<QWidget *>();
    for (QWidget *w : widgets) {
        if (std::strcmp(w->metaObject()->className(), "Konsole::TerminalDisplay") == 0) {
            display = w;
            break;
        }
    }
    if (!display) {
        return false;
    }

    using SessionFn = QPointer<QObject> (*)(const QWidget *);
    static SessionFn resolveSession = []() -> SessionFn {
        constexpr const char *symbol = "_ZNK7Konsole15TerminalDisplay7sessionEv";
        if (void *fn = dlsym(RTLD_DEFAULT, symbol)) {
            return reinterpret_cast<SessionFn>(fn);
        }
        struct Search {
            const char *symbol;
            void *fn = nullptr;
        } search{symbol, nullptr};
        dl_iterate_phdr(
            [](dl_phdr_info *info, size_t, void *data) -> int {
                auto *s = static_cast<Search *>(data);
                if (!info->dlpi_name || !std::strstr(info->dlpi_name, "libkonsoleprivate")) {
                    return 0;
                }
                if (void *handle = dlopen(info->dlpi_name, RTLD_LAZY | RTLD_NOLOAD)) {
                    s->fn = dlsym(handle, s->symbol);
                    dlclose(handle);
                    return s->fn ? 1 : 0;
                }
                return 0;
            },
            &search);
        return reinterpret_cast<SessionFn>(search.fn);
    }();

    if (!resolveSession) {
        return false;
    }
    const QPointer<QObject> session = resolveSession(display);
    if (!session || std::strcmp(session->metaObject()->className(), "Konsole::Session") != 0) {
        return false;
    }
    return QMetaObject::invokeMethod(session.data(), "profileChangeCommandReceived", Q_ARG(QString, u"ColorScheme="_s + scheme));
}

class PaneButton : public QAbstractButton
{
public:
    enum Kind {
        ToTab,
        ToWindow,
        Close,
    };

    PaneButton(Kind kind, const QString &tooltip, QWidget *parent)
        : QAbstractButton(parent)
        , m_kind(kind)
    {
        setFixedSize(s_headerButtonSize, s_headerButtonSize);
        setAttribute(Qt::WA_Hover);
        setFocusPolicy(Qt::NoFocus);
        setToolTip(tooltip);
        setAccessibleName(tooltip);
    }

    void setInk(const QColor &ink)
    {
        m_ink = ink;
        update();
    }

protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing);
        QColor ink = m_ink.isValid() ? m_ink : palette().color(QPalette::Active, QPalette::WindowText);
        if (underMouse()) {
            QColor fill = ink;
            fill.setAlphaF(isDown() ? 0.14 : 0.08);
            painter.setPen(Qt::NoPen);
            painter.setBrush(fill);
            painter.drawRoundedRect(rect().adjusted(1, 1, -1, -1), 4, 4);
        } else {
            ink.setAlphaF(0.7);
        }
        const QRectF r = QRectF(rect()).adjusted(6, 6, -6, -6);
        painter.setPen(QPen(ink, 1.2, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        painter.setBrush(Qt::NoBrush);
        if (m_kind == Close) {
            painter.drawLine(r.topLeft(), r.bottomRight());
            painter.drawLine(r.topRight(), r.bottomLeft());
        } else if (m_kind == ToTab) {
            // A tab outline with a small upward arrow.
            painter.drawRoundedRect(QRectF(r.left(), r.top() + 3, r.width(), r.height() - 3), 1.5, 1.5);
            painter.drawLine(QPointF(r.left() + 1, r.top() + 3), QPointF(r.left() + 2, r.top()));
            painter.drawLine(QPointF(r.left() + 2, r.top()), QPointF(r.left() + r.width() * 0.55, r.top()));
            painter.drawLine(QPointF(r.left() + r.width() * 0.55, r.top()), QPointF(r.left() + r.width() * 0.65, r.top() + 3));
        } else {
            // Arrow pointing out to the top-right of a small window box.
            painter.drawLine(QPointF(r.left(), r.top() + 2), QPointF(r.left(), r.bottom()));
            painter.drawLine(QPointF(r.left(), r.bottom()), QPointF(r.right() - 2, r.bottom()));
            painter.drawLine(QPointF(r.right() - 2, r.bottom()), QPointF(r.right() - 2, r.center().y() + 1));
            painter.drawLine(QPointF(r.left(), r.top() + 2), QPointF(r.center().x() - 1, r.top() + 2));
            painter.drawLine(QPointF(r.center().x(), r.center().y()), r.topRight());
            painter.drawLine(r.topRight(), QPointF(r.right() - 4, r.top()));
            painter.drawLine(r.topRight(), QPointF(r.right(), r.top() + 4));
        }
    }

private:
    Kind m_kind;
    QColor m_ink;
};
}

/** Slim draggable header bar shown above each pane only when a tab is split. */
class PaneHeader : public QWidget
{
public:
    explicit PaneHeader(Pane *pane)
        : QWidget(pane)
        , m_pane(pane)
    {
        setFixedHeight(s_headerHeight);
        setFocusPolicy(Qt::NoFocus);
        auto *row = new QHBoxLayout(this);
        row->setContentsMargins(8, 2, 4, 1);
        row->setSpacing(2);
        row->addStretch(1);

        m_toTab = new PaneButton(PaneButton::ToTab, i18nc("@action:button", "Move Pane to New Tab"), this);
        connect(m_toTab, &QAbstractButton::clicked, pane, &Pane::detachToTabRequested);
        row->addWidget(m_toTab);

        m_toWindow = new PaneButton(PaneButton::ToWindow, i18nc("@action:button", "Move Pane to New Window"), this);
        connect(m_toWindow, &QAbstractButton::clicked, pane, &Pane::detachToWindowRequested);
        row->addWidget(m_toWindow);

        m_close = new PaneButton(PaneButton::Close, i18nc("@action:button", "Close Pane"), this);
        connect(m_close, &QAbstractButton::clicked, pane, &Pane::closeRequested);
        row->addWidget(m_close);
    }

    void setActive(bool active)
    {
        if (m_active != active) {
            m_active = active;
            update();
        }
    }

    void setSurface(const QColor &paneBg)
    {
        m_paneBg = paneBg;
        const QColor ink = effectiveInk();
        m_toTab->setInk(ink);
        m_toWindow->setInk(ink);
        m_close->setInk(ink);
        update();
    }

protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing);

        const QColor bg = effectiveBackground();
        painter.fillRect(rect(), bg);

        const QColor ink = effectiveInk();
        QColor border = ink;
        border.setAlphaF(0.12);
        painter.fillRect(QRect(0, height() - 1, width(), 1), border);

        if (m_active) {
            painter.fillRect(QRect(0, 0, width(), 2), palette().color(QPalette::Active, QPalette::Highlight));
        }

        // Subtle drag-grip dots on the left.
        QColor grip = ink;
        grip.setAlphaF(m_active ? 0.45 : 0.28);
        painter.setPen(Qt::NoPen);
        painter.setBrush(grip);
        for (int row = 0; row < 3; ++row) {
            for (int col = 0; col < 2; ++col) {
                painter.drawEllipse(QPointF(8 + col * 3.5, 9 + row * 3.5), 0.9, 0.9);
            }
        }

        // Pane title between grip and buttons.
        const int buttonsLeft = m_toTab->geometry().left();
        const QRect textRect(18, 2, std::max(0, buttonsLeft - 22), height() - 3);
        QColor textInk = ink;
        if (!m_active) {
            textInk.setAlphaF(0.62);
        }
        QFont font = this->font();
        font.setPointSizeF(std::max(8.0, font.pointSizeF() - 1.0));
        painter.setFont(font);
        painter.setPen(textInk);
        const QString elided = painter.fontMetrics().elidedText(m_pane->title(), Qt::ElideRight, textRect.width());
        painter.drawText(textRect, Qt::AlignLeft | Qt::AlignVCenter | Qt::TextSingleLine, elided);
    }

    void mousePressEvent(QMouseEvent *event) override
    {
        if (event->button() == Qt::LeftButton) {
            m_pressed = event->position().toPoint();
            m_dragging = true;
            m_pane->setFocus();
            return;
        }
        QWidget::mousePressEvent(event);
    }

    void mouseMoveEvent(QMouseEvent *event) override
    {
        if (m_dragging && (event->buttons() & Qt::LeftButton)
            && (event->position().toPoint() - m_pressed).manhattanLength() >= QApplication::startDragDistance()) {
            m_dragging = false;
            Q_EMIT m_pane->dragRequested(m_pressed);
            return;
        }
        QWidget::mouseMoveEvent(event);
    }

    void mouseReleaseEvent(QMouseEvent *event) override
    {
        m_dragging = false;
        QWidget::mouseReleaseEvent(event);
    }

    void contextMenuEvent(QContextMenuEvent *event) override
    {
        m_pane->setFocus();
        Q_EMIT m_pane->menuRequested(event->globalPos());
    }

    void changeEvent(QEvent *event) override
    {
        if (event->type() == QEvent::PaletteChange) {
            setSurface(m_paneBg);
        }
        QWidget::changeEvent(event);
    }

private:
    QColor effectiveBackground() const
    {
        if (m_paneBg.isValid()) {
            const bool dark = Pane::contrastingInk(m_paneBg) == Qt::white;
            return dark ? m_paneBg.lighter(118) : m_paneBg.darker(106);
        }
        return KColorScheme(QPalette::Active, KColorScheme::Window).background(KColorScheme::AlternateBackground).color();
    }

    QColor effectiveInk() const
    {
        if (m_paneBg.isValid()) {
            return Pane::contrastingInk(effectiveBackground());
        }
        return palette().color(QPalette::Active, QPalette::WindowText);
    }

    Pane *m_pane;
    PaneButton *m_toTab = nullptr;
    PaneButton *m_toWindow = nullptr;
    PaneButton *m_close = nullptr;
    QColor m_paneBg;
    QPoint m_pressed;
    bool m_active = false;
    bool m_dragging = false;
};

Pane::Pane(const Command &command, const QList<QAction *> &actions, QWidget *parent)
    : QWidget(parent)
    , m_title(i18nc("@title:tab until the shell says its name", "Terminal"))
    , m_header(new PaneHeader(this))
{
    for (QAction *action : actions) {
        m_actions.append(action);
    }
    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins({});
    layout->setSpacing(0);
    m_header->hide();
    layout->addWidget(m_header);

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
    layout->addWidget(m_part->widget(), 1);
    setFocusProxy(m_part->widget());

    connect(m_part, &KParts::Part::setWindowCaption, this, [this](const QString &title) {
        m_title = title;
        m_header->update();
        Q_EMIT titleChanged();
    });
    // The component deletes itself when its shell ends.
    connect(m_part, &QObject::destroyed, this, &Pane::finished);
    // By default it keeps every key, also those of our actions.
    connect(m_part, SIGNAL(overrideShortcut(QKeyEvent *, bool &)), this, SLOT(leaveShortcut(QKeyEvent *, bool &)));

    leaveOurKeys();
    useOurPanes();
    setupContextMenu();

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

    if (!command.colorScheme.isEmpty()) {
        setColorScheme(command.colorScheme);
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
        m_colorScheme.clear();
        m_backgroundColor = QColor();
        m_header->setSurface(m_backgroundColor);
        Q_EMIT themeChanged();
    }
}

QList<ColorScheme> Pane::colorSchemes()
{
    QMap<QString, ColorScheme> found;
    const auto scanDir = [&found](const QString &dirPath) {
        const QFileInfoList files = QDir(dirPath).entryInfoList({u"*.colorscheme"_s}, QDir::Files);
        for (const QFileInfo &info : files) {
            const QString id = info.completeBaseName();
            found.insert(id, parseColorSchemeFile(info.absoluteFilePath(), id));
        }
    };

    // Built-in schemes from libkonsoleprivate, then system and user folders (user overrides win).
    scanDir(u":/konsole/color-schemes"_s);
    const QStringList dirs = QStandardPaths::locateAll(QStandardPaths::GenericDataLocation, u"konsole"_s, QStandardPaths::LocateDirectory);
    for (auto it = dirs.crbegin(); it != dirs.crend(); ++it) {
        scanDir(*it);
    }

    QList<ColorScheme> result = found.values();
    std::ranges::sort(result, [](const ColorScheme &a, const ColorScheme &b) {
        return QString::compare(a.name, b.name, Qt::CaseInsensitive) < 0;
    });
    return result;
}

ColorScheme Pane::findColorScheme(const QString &id)
{
    for (const ColorScheme &scheme : colorSchemes()) {
        if (scheme.id.compare(id, Qt::CaseInsensitive) == 0) {
            return scheme;
        }
    }
    return {};
}

QColor Pane::contrastingInk(const QColor &background)
{
    const auto linear = [](qreal c) {
        return c <= 0.03928 ? c / 12.92 : std::pow((c + 0.055) / 1.055, 2.4);
    };
    const qreal lum = 0.2126 * linear(background.redF()) + 0.7152 * linear(background.greenF()) + 0.0722 * linear(background.blueF());
    return lum > 0.36 ? QColor(0x1B, 0x1B, 0x1B) : QColor(Qt::white);
}

QIcon Pane::colorSchemeIcon(const ColorScheme &scheme)
{
    constexpr int size = 16;
    QPixmap pixmap(size * 2, size * 2);
    pixmap.setDevicePixelRatio(2.0);
    pixmap.fill(Qt::transparent);

    QPainter painter(&pixmap);
    painter.setRenderHint(QPainter::Antialiasing);
    const QColor bg = scheme.background.isValid() ? scheme.background : QColor(0x27, 0x27, 0x27);
    const QColor fg = scheme.foreground.isValid() ? scheme.foreground : contrastingInk(bg);
    const QColor accent = scheme.accent.isValid() ? scheme.accent : fg;

    const QRectF box(0.5, 0.5, size - 1, size - 1);
    painter.setBrush(bg);
    QColor border = contrastingInk(bg);
    border.setAlphaF(0.28);
    painter.setPen(QPen(border, 1.0));
    painter.drawRoundedRect(box, 3.5, 3.5);

    painter.setPen(Qt::NoPen);
    painter.setBrush(fg);
    painter.drawRoundedRect(QRectF(3.5, 4.5, 9, 2), 1, 1);
    painter.setBrush(accent);
    painter.drawRoundedRect(QRectF(3.5, 9.0, 6, 2), 1, 1);
    painter.end();

    return QIcon(pixmap);
}

QString Pane::colorScheme() const
{
    return m_colorScheme;
}

bool Pane::followsTheme() const
{
    return m_followsTheme;
}

QColor Pane::backgroundColor() const
{
    return m_backgroundColor;
}

void Pane::setColorScheme(const QString &id)
{
    if (!isValid() || id.isEmpty()) {
        return;
    }
    const ColorScheme scheme = findColorScheme(id);
    const QString canonical = scheme.id.isEmpty() ? id : scheme.id;
    m_followsTheme = false;
    m_colorScheme = canonical;
    m_backgroundColor = scheme.background;
    applySessionColorScheme(m_part, canonical);
    m_header->setSurface(m_backgroundColor);
    Q_EMIT themeChanged();
}

void Pane::resetTheme()
{
    if (!isValid()) {
        return;
    }
    m_colorScheme.clear();
    m_backgroundColor = QColor();

    const auto config = KSharedConfig::openConfig(u"konsolerc"_s);
    const KConfigGroup group = config->group(u"LightDarkTheme"_s);
    m_followsTheme = group.readEntry("SyncProfileWithSystemTheme", false);
    if (m_followsTheme) {
        connect(QGuiApplication::styleHints(), &QStyleHints::colorSchemeChanged, this, &Pane::followTheme, Qt::UniqueConnection);
    }
    QString targetProfile = profile();
    if (m_followsTheme) {
        const bool dark = QGuiApplication::styleHints()->colorScheme() == Qt::ColorScheme::Dark;
        const QString themed = group.readEntry(dark ? "DarkThemeProfile" : "LightThemeProfile", QString());
        if (m_terminal->availableProfiles().contains(themed)) {
            targetProfile = themed;
        }
    }
    if (!targetProfile.isEmpty() && m_terminal->availableProfiles().contains(targetProfile)) {
        m_terminal->setCurrentProfile(targetProfile);
    }
    // Konsole keeps a per-session ColorScheme override if the profile name did not change: clear it explicitly.
    QString scheme = profileColorSchemeName(targetProfile);
    if (scheme.isEmpty()) {
        scheme = u"Breeze"_s;
    }
    applySessionColorScheme(m_part, scheme);

    m_header->setSurface(m_backgroundColor);
    Q_EMIT themeChanged();
}

void Pane::setWindowActions(const QList<QAction *> &actions)
{
    m_actions.clear();
    for (QAction *action : actions) {
        m_actions.append(action);
    }
    leaveOurKeys();
    useOurPanes();
}

void Pane::setShowHeader(bool show)
{
    m_header->setVisible(show);
}

bool Pane::headerVisible() const
{
    return m_header->isVisible();
}

void Pane::setActive(bool active)
{
    m_header->setActive(active);
}

void Pane::setCanDetach(bool toTab, bool toWindow)
{
    if (m_detachTabAction) {
        m_detachTabAction->setVisible(toTab);
    }
    if (m_detachWindowAction) {
        m_detachWindowAction->setVisible(toWindow);
    }
    if (m_closePaneAction) {
        m_closePaneAction->setVisible(toTab);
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
    m_header->setSurface(m_backgroundColor);
    Q_EMIT themeChanged();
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
                return std::ranges::any_of(m_actions, [&key](const QPointer<QAction> &ours) {
                    return ours && ours->shortcuts().contains(key);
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
        const auto ours = std::ranges::find_if(m_actions, [&name](const QPointer<QAction> &action) {
            return action && action->objectName() == name;
        });
        for (const KXMLGUIClient *client : clients()) {
            if (QAction *action = client->actionCollection()->action(theirs); action && ours != m_actions.cend()) {
                action->disconnect(SIGNAL(triggered(bool)));
                connect(action, &QAction::triggered, *ours, &QAction::trigger);
            }
        }
    }
}

void Pane::setupContextMenu()
{
    if (!isValid()) {
        return;
    }
    auto *separator = new QAction(this);
    separator->setSeparator(true);

    auto *themeMenu = new QMenu(this);
    connect(themeMenu, &QMenu::aboutToShow, this, [this, themeMenu] {
        populateThemeMenu(themeMenu);
    });
    m_themeAction = new QAction(QIcon::fromTheme(u"preferences-desktop-color"_s), i18nc("@title:menu", "Theme"), this);
    m_themeAction->setMenu(themeMenu);

    m_detachTabAction = new QAction(QIcon::fromTheme(u"tab-detach"_s), i18nc("@action:inmenu", "Move Pane to New Tab"), this);
    connect(m_detachTabAction, &QAction::triggered, this, &Pane::detachToTabRequested);
    m_detachTabAction->setVisible(false);

    m_detachWindowAction = new QAction(QIcon::fromTheme(u"window-new"_s), i18nc("@action:inmenu", "Move Pane to New Window"), this);
    connect(m_detachWindowAction, &QAction::triggered, this, &Pane::detachToWindowRequested);
    m_detachWindowAction->setVisible(false);

    m_closePaneAction = new QAction(QIcon::fromTheme(u"tab-close"_s), i18nc("@action:inmenu", "Close Pane"), this);
    connect(m_closePaneAction, &QAction::triggered, this, &Pane::closeRequested);
    m_closePaneAction->setVisible(false);

    const QList<QAction *> extra{separator, m_themeAction, m_detachTabAction, m_detachWindowAction, m_closePaneAction};
    QMetaObject::invokeMethod(m_part, "setContextMenuAdditionalActions", Q_ARG(QList<QAction *>, extra));
}

void Pane::populateThemeMenu(QMenu *menu)
{
    menu->clear();
    auto *group = new QActionGroup(menu);
    group->setExclusive(true);

    QAction *systemAction = menu->addAction(i18nc("@action:inmenu", "System Theme"), this, &Pane::resetTheme);
    systemAction->setCheckable(true);
    systemAction->setChecked(m_colorScheme.isEmpty());
    group->addAction(systemAction);

    const QList<ColorScheme> schemes = colorSchemes();
    if (!schemes.isEmpty()) {
        menu->addSeparator();
    }
    for (const ColorScheme &scheme : schemes) {
        QAction *item = menu->addAction(colorSchemeIcon(scheme), QString(scheme.name).replace(u'&', "&&"_L1), this, [this, id = scheme.id] {
            setColorScheme(id);
        });
        item->setCheckable(true);
        item->setChecked(m_colorScheme.compare(scheme.id, Qt::CaseInsensitive) == 0);
        group->addAction(item);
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
    for (const QPointer<QAction> &action : std::as_const(m_actions)) {
        if (action && action->isEnabled() && action->shortcuts().contains(pressed)) {
            terminal = false;
            return;
        }
    }
}
