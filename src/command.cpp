#include "command.h"

#include <KShell>

using namespace Qt::StringLiterals;

QStringList Command::takeProgram(QStringList &arguments)
{
    const qsizetype at = arguments.indexOf("-e"_L1);
    if (at < 0) {
        return {};
    }
    QStringList program = arguments.mid(at + 1);
    arguments.resize(at);
    // Some programs send the whole line as a single argument.
    if (program.size() == 1) {
        KShell::Errors error;
        const QStringList parts = KShell::splitArgs(program.first(), KShell::AbortOnMeta | KShell::TildeExpand, &error);
        program = error == KShell::NoError ? parts : QStringList{u"/bin/sh"_s, u"-c"_s, program.first()};
    }
    return program;
}
