// Installed games of the launchers besides Steam: Heroic, Faugus Launcher, the
// Epic Games Launcher in Wine, and Xodus Nexus
#pragma once

#include <QList>
#include <QString>
#include <QStringList>

struct LauncherGame {
    QString launcher {};
    QString name {};
    QString program {};      // name of the file that is started
    QStringList others {};   // programs that draw the game instead of it
    qint64 played = 0;       // seconds since 1970
    QString cover {}, hero {}; // local files
    bool runCommand = false; // the launcher starts it with nvapp-run
};

// "steam" is the folder of Steam, or empty. Its Proton prefixes may contain the Epic Games Launcher.
QList<LauncherGame> launcherGames(const QString &steam);
