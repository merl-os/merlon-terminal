#include "window.h"

#include <KAboutData>
#include <KCrash>
#include <KIconTheme>
#include <KLocalizedString>
#include <QApplication>
#include <QCommandLineParser>
#include <QDir>
#include <QTimer>

using namespace Qt::StringLiterals;

int main(int argc, char **argv)
{
    KIconTheme::initTheme();
    QApplication app(argc, argv);

    // When running from the build directory, translations are not installed yet.
    const QDir buildLocale(QCoreApplication::applicationDirPath() + "/../locale"_L1);
    if (buildLocale.exists()) {
        KLocalizedString::addDomainLocaleDir("merlonterminal", buildLocale.absolutePath());
    }
    KLocalizedString::setApplicationDomain("merlonterminal");

    KAboutData about(u"merlonterminal"_s, i18nc("@title application name", "Terminal"), u"0.1.0"_s);
    about.setOrganizationDomain("plasmacenter");
    // Flatpak gives the desktop file the name of the package.
    about.setDesktopFileName(qEnvironmentVariable("FLATPAK_ID", u"merlonterminal"_s));
    about.setLicense(KAboutLicense::GPL_V3, KAboutLicense::OrLaterVersions);
    KAboutData::setApplicationData(about);
    KCrash::initialize();

    QStringList arguments = QApplication::arguments();
    Command command;
    command.program = Command::takeProgram(arguments);
    QCommandLineParser parser;
    about.setupCommandLine(&parser);
    parser.addOption({u"workdir"_s, i18nc("@info:shell", "Folder to open it in"), u"folder"_s, QDir::currentPath()});
    parser.addOption({u"profile"_s, i18nc("@info:shell", "Profile of Konsole to use"), u"name"_s});
    // Only so that --help shows it: takeProgram() has already taken it.
    parser.addOption({u"e"_s, i18nc("@info:shell", "Run a program instead of the shell; it takes everything that follows"), u"program"_s});
    parser.addOption({u"screenshot"_s, i18nc("@info:shell", "Save a picture of the window to a file and quit"), u"file"_s});
    parser.process(arguments);
    about.processCommandLine(&parser);
    command.folder = parser.value(u"workdir"_s);
    command.profile = parser.value(u"profile"_s);

    auto *window = new Window(command);
    window->setAttribute(Qt::WA_DeleteOnClose);
    window->show();
    if (parser.isSet(u"screenshot"_s)) {
        QTimer::singleShot(2000, &app, [window, file = parser.value(u"screenshot"_s)] {
            QCoreApplication::exit(window->grab().save(file) ? 0 : 1);
        });
    }
    return app.exec();
}
