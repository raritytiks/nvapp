#include "launchers.h"

#include "paths.h"

#include <QCryptographicHash>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QHash>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSet>

#include <algorithm>

namespace {

QJsonDocument readJson(const QString &path)
{
    QFile file(path);
    return file.open(QIODevice::ReadOnly) ? QJsonDocument::fromJson(file.readAll()) : QJsonDocument();
}

// The name of the file, from a path of Linux or Windows. It ends up in the
// files for the layer, so nothing that could start a new line there.
QString programName(const QString &path)
{
    const QString name = path.mid(std::max(path.lastIndexOf('/'), path.lastIndexOf('\\')) + 1).trimmed();
    const bool broken = std::any_of(name.begin(), name.end(), [](QChar c) { return c.category() == QChar::Other_Control; });
    return broken ? QString() : name;
}

// Unreal Engine games are often started by a small program in the main folder,
// and drawn by another one: <project>/Binaries/Win64/<project>-Win64-Shipping.exe
QStringList gamePrograms(const QString &folder, const QString &program)
{
    QStringList found;
    if (folder.isEmpty())
        return found;
    const QDir root(folder);
    for (const QString &project : root.entryList(QDir::Dirs | QDir::NoDotAndDotDot)) {
        if (project == "Engine") // its tools have such names too
            continue;
        for (const char *platform : {"Win64", "WinGDK", "Win32"}) {
            const QDir binaries(root.filePath(project + "/Binaries/" + platform));
            for (const QString &file : binaries.entryList({"*-Shipping.exe"}, QDir::Files)) {
                const QString name = programName(file);
                if (!name.isEmpty() && name.compare(program, Qt::CaseInsensitive) != 0)
                    found << name;
            }
        }
    }
    return found;
}

qint64 seconds(const QString &time)
{
    const QDateTime parsed = QDateTime::fromString(time, Qt::ISODateWithMs);
    return parsed.isValid() ? parsed.toSecsSinceEpoch() : 0;
}

QString existing(const QString &path)
{
    return !path.isEmpty() && QFile::exists(path) ? path : QString();
}

void add(QList<LauncherGame> &games, LauncherGame game, const QString &executable, const QString &folder)
{
    game.program = programName(executable);
    if (game.program.isEmpty() || game.name.isEmpty())
        return;
    game.others = gamePrograms(folder, game.program);
    games << game;
}

// ---------------------------------------------------------------------------
// Heroic

QString heroic() { return paths::xdgConfig() + "/heroic"; }

// GOG and Amazon describe how a game starts in a file next to it
QString storeExecutable(const QString &folder, const QString &id)
{
    const QJsonArray tasks = readJson(folder + "/goggame-" + id + ".info")["playTasks"].toArray();
    for (const QJsonValue &task : tasks) {
        if (task["isPrimary"].toBool())
            return task["path"].toString();
    }
    return readJson(folder + "/fuel.json")["Main"]["Command"].toString();
}

// Heroic saves pictures under the hash of their address. Covers from Epic are
// loaded in a smaller size.
QString heroicPicture(const QJsonObject &game, const QStringList &keys)
{
    for (const QString &key : keys) {
        const QString address = game[key].toString();
        if (address.isEmpty())
            continue;
        if (address.startsWith("file://"))
            return existing(address.mid(7));
        for (const char *size : {"", "?h=400&resize=1&w=300"}) {
            const QByteArray hash = QCryptographicHash::hash((address + size).toUtf8(), QCryptographicHash::Sha256);
            const QString file = heroic() + "/images-cache/" + QString::fromLatin1(hash.toHex());
            if (QFile::exists(file))
                return file;
        }
    }
    return {};
}

QList<LauncherGame> heroicGames()
{
    struct Install { QString id, folder, executable; };
    QList<Install> installs;
    QHash<QString, QJsonObject> details; // titles and pictures, by id
    const auto install = [&](const QString &id, const QJsonValue &game) {
        if (!id.isEmpty() && !game["is_dlc"].toBool())
            installs << Install {id, game["install_path"].toString(), game["executable"].toString()};
    };

    for (const QString store : {"legendary", "gog", "nile", "zoom", "itchio"}) {
        const QJsonDocument library = readJson(heroic() + "/store_cache/" + store + "_library.json");
        for (const char *key : {"library", "games"}) {
            for (const QJsonValue &game : library[key].toArray()) {
                const QString id = game["app_name"].toString();
                details[id] = game.toObject();
                // The other stores have a list of their own, which is newer than this one
                if (store == "itchio" && game["is_installed"].toBool())
                    install(id, game["install"]);
            }
        }
    }
    for (const QJsonValue &game : readJson(heroic() + "/sideload_apps/library.json")["games"].toArray()) {
        const QString id = game["app_name"].toString();
        details[id] = game.toObject();
        if (game["is_installed"].toBool())
            install(id, game["install"]);
    }
    const QJsonObject epic = readJson(heroic() + "/legendaryConfig/legendary/installed.json").object();
    for (auto it = epic.begin(); it != epic.end(); ++it) {
        if (!details.contains(it.key()))
            details[it.key()] = it->toObject();
        install(it.key(), *it);
    }
    for (const char *store : {"gog", "zoom"}) {
        for (const QJsonValue &game : readJson(heroic() + "/" + store + "_store/installed.json")["installed"].toArray())
            install(game["appName"].toString(), game);
    }
    for (const QJsonValue &game : readJson(heroic() + "/nile_config/nile/installed.json").array())
        installs << Install {game["id"].toString(), game["path"].toString(), {}};

    const QJsonDocument times = readJson(heroic() + "/store/timestamp.json");
    QList<LauncherGame> games;
    for (const Install &entry : std::as_const(installs)) {
        const QJsonObject detail = details.value(entry.id);
        LauncherGame game {.launcher = "Heroic", .name = detail["title"].toString()};
        game.played = seconds(times[entry.id]["lastPlayed"].toString());
        game.cover = heroicPicture(detail, {"art_square", "art_cover"});
        game.hero = heroicPicture(detail, {"art_background", "art_cover"});
        const QJsonValue settings = readJson(heroic() + "/GamesConfig/" + entry.id + ".json")[entry.id];
        for (const QJsonValue &wrapper : settings["wrapperOptions"].toArray())
            game.runCommand = game.runCommand || programName(wrapper["exe"].toString()) == "nvapp-run";
        add(games, game, entry.executable.isEmpty() ? storeExecutable(entry.folder, entry.id) : entry.executable,
            entry.folder);
    }
    return games;
}

// ---------------------------------------------------------------------------
// Faugus Launcher

QJsonArray faugusLibrary() { return readJson(paths::xdgData() + "/faugus-launcher/games.json").array(); }

QList<LauncherGame> faugusGames()
{
    const QString config = paths::xdgConfig() + "/faugus-launcher";
    const QJsonDocument epic = readJson(config + "/legendary/installed.json");
    const QJsonDocument gog = readJson(config + "/gog/installed.json");
    QList<LauncherGame> games;
    for (const QJsonValue &entry : faugusLibrary()) {
        LauncherGame game {.launcher = "Faugus Launcher", .name = entry["title"].toString()};
        game.played = seconds(entry["last_played"].toString());
        game.cover = existing(entry["cover"].toString());
        game.runCommand = entry["launch_arguments"].toString().contains("nvapp-run");
        // Games from a store are saved under their id there
        QJsonValue store = epic[entry["epic_app"].toString()];
        if (!store.isObject())
            store = gog[entry["gog_app"].toString()];
        QString executable = entry["path"].toString();
        QString folder = QFileInfo(executable).path();
        if (store.isObject()) {
            executable = store["executable"].toString();
            folder = store["install_path"].toString();
        }
        add(games, game, executable, executable.isEmpty() ? QString() : folder);
    }
    return games;
}

// ---------------------------------------------------------------------------
// Epic Games Launcher

// It can be in any Wine prefix. These are the usual places.
QStringList winePrefixes(const QString &steam)
{
    const QString home = QDir::homePath();
    QStringList candidates {home + "/.wine"};
    for (const QJsonValue &game : faugusLibrary())
        candidates << game["prefix"].toString();
    const QDir configs(heroic() + "/GamesConfig");
    for (const QString &file : configs.entryList({"*.json"}, QDir::Files))
        candidates << readJson(configs.filePath(file))[file.chopped(5)]["winePrefix"].toString();
    QStringList parents {home + "/Games", home + "/Games/umu", home + "/Games/Heroic/Prefixes",
                         paths::xdgData() + "/bottles/bottles"};
    if (!steam.isEmpty())
        parents << steam + "/steamapps/compatdata";
    for (const QString &parent : std::as_const(parents)) {
        for (const QFileInfo &folder : QDir(parent).entryInfoList(QDir::Dirs | QDir::NoDotAndDotDot))
            candidates << folder.filePath();
    }

    QStringList prefixes;
    for (const QString &candidate : std::as_const(candidates)) {
        if (candidate.isEmpty())
            continue;
        for (const char *inside : {"", "/pfx"}) { // Proton has the prefix in a folder
            const QString prefix = QDir(candidate + inside).canonicalPath();
            if (!prefix.isEmpty() && QFile::exists(prefix + "/drive_c") && !prefixes.contains(prefix))
                prefixes << prefix;
        }
    }
    return prefixes;
}

// C:\Games\Game in a Wine prefix as a folder of Linux
QString unixPath(const QString &prefix, QString path)
{
    path.replace('\\', '/');
    if (path.size() < 2 || path[1] != ':')
        return {};
    return prefix + "/dosdevices/" + path[0].toLower() + ":" + path.mid(2);
}

QList<LauncherGame> epicGames(const QString &steam)
{
    QList<LauncherGame> games;
    for (const QString &prefix : winePrefixes(steam)) {
        const QDir manifests(prefix + "/drive_c/ProgramData/Epic/EpicGamesLauncher/Data/Manifests");
        for (const QString &file : manifests.entryList({"*.item"}, QDir::Files)) {
            const QJsonDocument item = readJson(manifests.filePath(file));
            const QString main = item["MainGameAppName"].toString();
            const QJsonArray categories = item["AppCategories"].toArray();
            if (item["bIsIncompleteInstall"].toBool()
                || (!main.isEmpty() && main != item["AppName"].toString())        // an addition to a game
                || (!categories.isEmpty() && !categories.contains(QString("games")))) // Unreal Engine
                continue;
            add(games, {.launcher = "Epic Games Launcher", .name = item["DisplayName"].toString()},
                item["LaunchExecutable"].toString(), unixPath(prefix, item["InstallLocation"].toString()));
        }
    }
    return games;
}

// ---------------------------------------------------------------------------
// Xodus Nexus

QList<LauncherGame> xodusGames()
{
    QList<LauncherGame> games;
    for (const QJsonValue &entry : readJson(paths::xdgConfig() + "/xodus-nexus/launcher-state.json")["games"].toArray()) {
        if (entry["installState"].toString() == "incomplete")
            continue;
        LauncherGame game {.launcher = "Xodus Nexus", .name = entry["title"].toString()};
        game.runCommand = entry["launchTools"]["launchOptions"].toString().contains("nvapp-run");
        add(games, game, entry["executable"].toString(), entry["path"].toString());
    }
    return games;
}

} // namespace

QList<LauncherGame> launcherGames(const QString &steam)
{
    return heroicGames() + faugusGames() + epicGames(steam) + xodusGames();
}
