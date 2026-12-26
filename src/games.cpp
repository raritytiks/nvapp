#include "games.h"

#include "../layer/session.h"
#include "launchers.h"
#include "paths.h"

#include <QDateTime>
#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QSet>
#include <QRegularExpression>
#include <QUrl>

#include <algorithm>
#include <csignal>
#include <ctime>

namespace {

struct VdfReader {
    const QByteArray &text;
    qsizetype pos = 0;

    // Returns a word, "{" or "}", or an empty string at the end
    QByteArray next(bool *quoted)
    {
        *quoted = false;
        while (pos < text.size()) {
            const char c = text[pos];
            if (c == '/' && pos + 1 < text.size() && text[pos + 1] == '/') {
                while (pos < text.size() && text[pos] != '\n')
                    ++pos;
            } else if (QByteArrayView(" \t\r\n").contains(c)) {
                ++pos;
            } else {
                break;
            }
        }
        if (pos >= text.size())
            return {};
        if (text[pos] == '{' || text[pos] == '}')
            return text.mid(pos++, 1);
        QByteArray word;
        if (text[pos] != '"') {
            while (pos < text.size() && !QByteArrayView(" \t\r\n\"{}").contains(text[pos]))
                word += text[pos++];
            return word;
        }
        *quoted = true;
        for (++pos; pos < text.size() && text[pos] != '"'; ++pos) {
            if (text[pos] == '\\' && pos + 1 < text.size())
                ++pos;
            word += text[pos];
        }
        ++pos;
        return word;
    }

    QVariantMap block(int depth)
    {
        QVariantMap map;
        bool quoted;
        while (pos < text.size() && depth < 32) {
            const QByteArray key = next(&quoted);
            if (!quoted && (key.isEmpty() || key == "}"))
                break;
            const QByteArray value = next(&quoted);
            // Steam itself is not consistent about upper and lower case
            const QString name = QString::fromUtf8(key).toLower();
            if (!quoted && value == "{")
                map[name] = block(depth + 1);
            else
                map[name] = QString::fromUtf8(value);
        }
        return map;
    }
};

QVariantMap readVdf(const QString &path)
{
    QFile file(path);
    return file.open(QIODevice::ReadOnly) ? parseVdf(file.readAll()) : QVariantMap();
}

QString steamRoot()
{
    const QString home = QDir::homePath();
    for (const QString &path :
         {home + "/.local/share/Steam", home + "/.steam/steam", home + "/.steam/debian-installation",
          home + "/.var/app/com.valvesoftware.Steam/.local/share/Steam"}) {
        if (QFile::exists(path + "/steamapps/libraryfolders.vdf"))
            return QDir(path).canonicalPath();
    }
    return {};
}

// Things in the library that are not games
bool isTool(const QString &id, const QString &name)
{
    return id == "228980" || name.startsWith("Proton ") || name.startsWith("Steam Linux Runtime");
}

QString picture(const QString &cache, const QString &id, const QStringList &names)
{
    // Newer Steam versions put some of the pictures into a folder of their own
    QHash<QString, QString> found;
    QDirIterator it(cache + "/" + id, {"*.jpg", "*.png"}, QDir::Files, QDirIterator::Subdirectories);
    while (it.hasNext()) {
        const QString path = it.next();
        found[QFileInfo(path).fileName()] = path;
    }
    for (const QString &name : names) {
        if (found.contains(name))
            return QUrl::fromLocalFile(found[name]).toString();
        if (QFile::exists(cache + "/" + id + "_" + name))
            return QUrl::fromLocalFile(cache + "/" + id + "_" + name).toString();
    }
    return {};
}

} // namespace

QVariantMap parseVdf(const QByteArray &text)
{
    VdfReader reader {text};
    return reader.block(0);
}

Games::Games(QObject *parent) : QObject(parent)
{
    connect(&m_timer, &QTimer::timeout, this, &Games::readSessions);
    m_timer.start(500);
    refresh();
}

void Games::setActive(bool active)
{
    m_active = active;
    active ? m_timer.start(500) : m_timer.stop();
}

void Games::refresh()
{
    m_library.clear();
    m_names.clear();
    m_launch.clear();
    m_programs.clear();
    m_others.clear();

    const QString steam = steamRoot();
    if (!steam.isEmpty())
        readSteam(steam);
    readLaunchers(steam);
    std::sort(m_library.begin(), m_library.end(), [](const QVariant &a, const QVariant &b) {
        const auto x = a.toMap(), y = b.toMap();
        const qint64 px = x["played"].toLongLong(), py = y["played"].toLongLong();
        return px != py ? px > py
                        : x["name"].toString().localeAwareCompare(y["name"].toString()) < 0;
    });
    emit libraryChanged();
}

void Games::readSteam(const QString &root)
{
    const QString cache = root + "/appcache/librarycache";
    const QVariantMap folders =
        readVdf(root + "/steamapps/libraryfolders.vdf")["libraryfolders"].toMap();
    QSet<QString> paths {root};
    for (const QVariant &folder : folders) {
        const QString path = folder.toMap()["path"].toString();
        if (!path.isEmpty())
            paths << QDir(path).canonicalPath();
    }
    for (const QString &path : std::as_const(paths)) {
        const QDir apps(path + "/steamapps");
        for (const QString &file : apps.entryList({"appmanifest_*.acf"}, QDir::Files)) {
            const QVariantMap app = readVdf(apps.filePath(file))["appstate"].toMap();
            const QString id = app["appid"].toString();
            const QString name = app["name"].toString();
            const QString profile = "steam:" + id;
            if (id.isEmpty() || name.isEmpty() || isTool(id, name) || m_names.contains(profile))
                continue;
            m_names[profile] = name;
            m_library << QVariantMap {
                {"id", profile},
                {"name", name},
                {"launcher", "Steam"},
                {"played", app["lastplayed"].toLongLong()},
                {"cover", picture(cache, id, {"library_600x900.jpg", "library_capsule.jpg",
                                              "library_600x900_2x.jpg"})},
                {"hero", picture(cache, id, {"library_hero.jpg", "library_header.jpg",
                                             "header.jpg"})},
            };
        }
    }

    // Launch options are saved for each user of this computer
    const QDir users(root + "/userdata");
    for (const QString &user : users.entryList(QDir::Dirs | QDir::NoDotAndDotDot)) {
        const QVariantMap steam = readVdf(users.filePath(user) + "/config/localconfig.vdf")
                                      ["userlocalconfigstore"].toMap()["software"].toMap()
                                      ["valve"].toMap()["steam"].toMap()["apps"].toMap();
        for (auto it = steam.begin(); it != steam.end(); ++it) {
            const QString options = it->toMap()["launchoptions"].toString();
            if (!options.isEmpty())
                m_launch["steam:" + it.key()] += " " + options;
        }
    }
}

// These games are recognized by their program. Two that have the same one, such
// as a game in two launchers, share a profile and an entry in the library.
void Games::readLaunchers(const QString &steam)
{
    QMap<QString, QVariantMap> entries;
    for (const LauncherGame &game : launcherGames(steam)) {
        const QString program = game.program.toLower();
        const QString profile = m_programs.value(program, "exe:" + game.program);
        m_programs[program] = profile;
        for (const QString &other : game.others) {
            if (!m_others[profile].contains(other))
                m_others[profile] << other;
        }
        if (game.runCommand)
            m_launch[profile] = "nvapp-run";

        QVariantMap &entry = entries[profile];
        const auto join = [&](const char *key, const QString &text) {
            QStringList all = entry[key].toString().split(" / ", Qt::SkipEmptyParts);
            if (!all.contains(text))
                all << text;
            entry[key] = all.join(" / ");
        };
        entry["id"] = profile;
        join("name", game.name);
        join("launcher", game.launcher);
        entry["played"] = std::max(entry["played"].toLongLong(), game.played);
        for (const auto &[key, file] : {std::pair("cover", game.cover), std::pair("hero", game.hero)}) {
            if (entry[key].toString().isEmpty())
                entry[key] = file.isEmpty() ? QString() : QUrl::fromLocalFile(file).toString();
        }
    }
    for (const QVariantMap &entry : std::as_const(entries)) {
        m_names[entry["id"].toString()] = entry["name"].toString();
        m_library << entry;
    }
    // A program that is started itself counts more than one that belongs to another
    for (auto it = m_others.begin(); it != m_others.end(); ++it) {
        for (const QString &other : *it) {
            if (!m_programs.contains(other.toLower()))
                m_programs[other.toLower()] = it.key();
        }
    }
}

// Proton also sets a Steam app id for games from other stores
QString Games::profileOf(const QString &steamAppId, const QString &process) const
{
    const QString steam = "steam:" + steamAppId;
    if (!steamAppId.isEmpty() && m_names.contains(steam))
        return steam;
    return m_programs.value(process.toLower(), steamAppId.isEmpty() ? "exe:" + process : steam);
}

// Surface only recognized switches. Never display or execute the raw Steam command.
QStringList Games::launchOverrides(const QString &profile) const
{
    if (!profile.startsWith("steam:"))
        return {};
    const QString options = m_launch.value(profile);
    QStringList result;
    static const QRegularExpression noSync(R"(\b(?:dxgi\.syncInterval|d3d9\.presentInterval)\s*=\s*0\b)");
    static const QRegularExpression cap(R"((?:^|\s)-setfps\s+(\d+)\b)");
    if (noSync.match(options).hasMatch())
        result << "DXVK V-Sync off";
    if (const auto match = cap.match(options); match.hasMatch())
        result << "Game limit " + match.captured(1) + " FPS";
    if (options.contains("gamemoderun"))
        result << "GameMode";
    return result;
}

bool Games::usesRunCommand(const QString &profile) const
{
    return m_launch.value(profile).contains("nvapp-run");
}

void Games::readSessions()
{
    timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    const quint64 now = quint64(ts.tv_sec) * 1000000000ull + quint64(ts.tv_nsec);

    QVariantList running;
    const QDir directory(paths::xdgCache() + "/nvapp/sessions");
    for (const QString &name : directory.entryList(QDir::Files)) {
        QFile file(directory.filePath(name));
        SessionData data;
        if (!file.open(QIODevice::ReadOnly)
            || file.read(reinterpret_cast<char *>(&data), sizeof(data)) != sizeof(data)
            || data.magic != kSessionMagic)
            continue;
        if (kill(pid_t(data.pid), 0) != 0 && errno == ESRCH) {
            file.remove(); // the game crashed
            continue;
        }
        if (data.frames < 2 || now - data.lastPresentNs > 3000000000ull)
            continue;

        // Average over the last second, and the slowest frames of all that are saved
        const quint32 count = quint32(std::min<quint64>(data.frames - 1, kSessionFrames - 1));
        QList<quint32> times;
        quint64 sum = 0, second = 0;
        int frames = 0;
        for (quint32 i = 0; i < count; ++i) {
            const quint32 us = data.frameTimeUs[(data.frames - 1 - i) % kSessionFrames];
            if (!us)
                continue;
            times << us;
            sum += us;
            if (sum <= 1000000) {
                second = sum;
                ++frames;
            }
        }
        if (times.isEmpty())
            continue;
        if (!frames) {
            frames = 1;
            second = times.first();
        }
        QVariantList history;
        for (qsizetype i = std::min<qsizetype>(times.size(), 120); i-- > 0;)
            history << times[i] / 1000.0;
        std::sort(times.begin(), times.end(), std::greater());
        const quint32 slow = times[times.size() / 100];

        data.process[sizeof(data.process) - 1] = 0;
        const QString process = QString::fromUtf8(data.process);
        const QString appId = data.steamAppId ? QString::number(data.steamAppId) : QString();
        const QString profile = profileOf(appId, process);
        running << QVariantMap {
            {"id", profile},
            {"pid", data.pid},
            {"name", m_names.value(profile, process)},
            {"fps", frames * 1000000.0 / double(second)},
            {"lowFps", 1000000.0 / slow},
            {"mode", data.mode},
            {"limit", data.fpsLimit},
            {"latency", data.latencyUs / 1000.0},
            {"width", data.width},
            {"height", data.height},
            {"history", history},
        };
    }
    if (running.isEmpty() && m_running.isEmpty())
        return;
    m_running = running;
    emit runningChanged();
}
