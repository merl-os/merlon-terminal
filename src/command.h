#pragma once

#include <QString>
#include <QStringList>

/** What a window opens with: a folder and, instead of the shell, a program. */
struct Command {
    QString folder;
    QStringList program; ///< the program and its arguments; empty for the shell
    QString profile;
    QString colorScheme;

    /**
     * Takes “-e program arguments…” out of the arguments, as every terminal does: what comes after it
     * belongs to the program, even if it looks like an option of ours.
     */
    static QStringList takeProgram(QStringList &arguments);
};
