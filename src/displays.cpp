#include "displays.h"

#include "paths.h"
#include "vibrance.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QMap>
#include <QProcess>
#include <QSaveFile>
#include <QStandardPaths>

#include <algorithm>
#include <cmath>

namespace {

// kscreen-doctor has to talk to the compositor, whatever this app was told to use
QProcess *newProcess(QObject *parent)
{
    auto *process = new QProcess(parent);
    QProcessEnvironment environment = QProcessEnvironment::systemEnvironment();
    environment.remove("QT_QPA_PLATFORM");
    process->setProcessEnvironment(environment);
    return process;
}

QString vibranceFile() { return paths::config() + "/vibrance.json"; }
QString autostartFile() { return paths::xdgConfig() + "/autostart/nvapp-vibrance.desktop"; }

QJsonObject savedVibrance()
{
    QFile file(vibranceFile());
    return file.open(QIODevice::ReadOnly) ? QJsonDocument::fromJson(file.readAll()).object() : QJsonObject();
}

int strongest(int value) { return value < 0 ? -vibrance::kMin : vibrance::kMax; }
int toDriver(int percent) { return int(std::lround(percent * strongest(percent) / 100.0)); }
int toPercent(int value) { return int(std::lround(value * 100.0 / strongest(value))); }

bool writeFile(const QString &path, const QByteArray &data)
{
    QDir().mkpath(QFileInfo(path).path());
    QSaveFile file(path);
    return file.open(QIODevice::WriteOnly) && file.write(data) == data.size() && file.commit();
}

} // namespace

Displays::Displays(QObject *parent) : QObject(parent)
{
    if (qEnvironmentVariable("XDG_CURRENT_DESKTOP").contains("KDE"))
        m_program = QStandardPaths::findExecutable("kscreen-doctor");
    refresh();
}

QVariantList Displays::parse(const QByteArray &json)
{
    static const char *const kVrr[] = {"never", "always", "automatic"};
    QVariantList list;
    const QJsonArray outputs = QJsonDocument::fromJson(json)["outputs"].toArray();
    for (const QJsonValue &value : outputs) {
        const QJsonObject output = value.toObject();
        if (!output["connected"].toBool() || !output["enabled"].toBool())
            continue;

        // Resolutions, largest first, each with its refresh rates
        struct Mode { QString id; double rate; };
        QMap<QPair<int, int>, QList<Mode>> sizes;
        QString resolution;
        double currentRate = 0;
        for (const QJsonValue &m : output["modes"].toArray()) {
            const QJsonObject size = m["size"].toObject();
            const int width = size["width"].toInt(), height = size["height"].toInt();
            const Mode mode {m["id"].toString(), m["refreshRate"].toDouble()};
            sizes[{-width * height, -width}] << mode;
            if (mode.id == output["currentModeId"].toString()) {
                resolution = QStringLiteral("%1 × %2").arg(width).arg(height);
                currentRate = mode.rate;
            }
        }
        QVariantList resolutions;
        for (auto it = sizes.begin(); it != sizes.end(); ++it) {
            const int width = -it.key().second, height = it.key().first / it.key().second;
            QList<Mode> modes = *it;
            std::sort(modes.begin(), modes.end(), [](auto &a, auto &b) { return a.rate > b.rate; });
            QVariantList rates;
            for (const Mode &mode : std::as_const(modes)) {
                rates << QVariantMap {{"value", mode.id}, {"rate", mode.rate},
                                      {"label", QStringLiteral("%1 Hz").arg(std::lround(mode.rate))}};
            }
            const QString label = QStringLiteral("%1 × %2").arg(width).arg(height);
            resolutions << QVariantMap {{"value", label}, {"label", label}, {"rates", rates}};
        }

        const QJsonObject millimetres = output["sizeMM"].toObject();
        const double diagonal =
            std::hypot(millimetres["width"].toDouble(), millimetres["height"].toDouble()) / 25.4;
        const int vrr = output["vrrPolicy"].toInt(-1);
        list << QVariantMap {
            {"name", output["name"].toString()},
            {"inches", diagonal > 5 ? int(std::lround(diagonal)) : 0},
            {"resolution", resolution},
            {"mode", output["currentModeId"].toString()},
            {"rate", currentRate},
            {"resolutions", resolutions},
            {"vrr", vrr >= 0 && vrr < 3 ? QString(kVrr[vrr]) : QString()},
            {"hdrSupported", output.contains("hdr")},
            {"hdr", output["hdr"].toBool()},
            {"scale", output["scale"].toDouble(1)},
            {"brightness", output.contains("brightness") ? output["brightness"].toDouble() : -1.0},
            {"main", output["priority"].toInt() == 1},
        };
    }
    return list;
}

void Displays::refresh()
{
    if (!supported())
        return;
    QProcess *process = newProcess(this);
    connect(process, &QProcess::finished, this, [this, process] {
        m_displays = parse(process->readAllStandardOutput());
        for (QVariant &entry : m_displays) {
            QVariantMap display = entry.toMap();
            if (const auto value = vibrance::get(display["name"].toString().toStdString())) {
                display["vibrance"] = toPercent(*value);
                entry = display;
            }
        }
        m_error = m_displays.isEmpty() ? QStringLiteral("Plasma reported no displays.") : QString();
        process->deleteLater();
        emit changed();
    });
    process->start(m_program, {"-j"});
}

void Displays::apply(const QString &display, const QVariantMap &changes)
{
    if (!supported())
        return;
    QStringList arguments;
    const QString output = "output." + display + ".";
    if (changes.contains("mode"))
        arguments << output + "mode." + changes["mode"].toString();
    if (changes.contains("vrr"))
        arguments << output + "vrrpolicy." + changes["vrr"].toString();
    if (changes.contains("hdr"))
        arguments << output + "hdr." + (changes["hdr"].toBool() ? "enable" : "disable");
    if (changes.contains("scale"))
        arguments << output + "scale." + QString::number(changes["scale"].toDouble(), 'g', 3);
    if (changes.contains("brightness"))
        arguments << output + "brightness."
                         + QString::number(std::lround(changes["brightness"].toDouble() * 100));
    if (arguments.isEmpty())
        return;
    QProcess *process = newProcess(this);
    connect(process, &QProcess::finished, this, [this, process](int code) {
        process->deleteLater();
        emit applied(code == 0);
        refresh();
    });
    process->start(m_program, arguments);
}

void Displays::setVibrance(const QString &display, int percent)
{
    percent = std::clamp(percent, -vibranceLimit(), vibranceLimit());
    if (vibrance::set(display.toStdString(), toDriver(percent))) {
        QJsonObject saved = savedVibrance();
        if (percent)
            saved[display] = percent;
        else
            saved.remove(display);
        if (saved.isEmpty()) {
            QFile::remove(vibranceFile());
            QFile::remove(autostartFile());
        } else {
            QString program = QStandardPaths::findExecutable("nvapp");
            if (program.isEmpty())
                program = QCoreApplication::applicationFilePath();
            writeFile(vibranceFile(), QJsonDocument(saved).toJson());
            writeFile(autostartFile(), "[Desktop Entry]\nType=Application\nName=nvapp digital vibrance\n"
                                       "Exec=\"" + program.toUtf8() + "\" --restore-vibrance\nNoDisplay=true\n");
        }
    }
    refresh();
}

void Displays::restoreVibrance()
{
    const QJsonObject saved = savedVibrance();
    for (auto it = saved.begin(); it != saved.end(); ++it)
        vibrance::set(it.key().toStdString(), toDriver(std::clamp(it->toInt(), -100, 100)));
}

QString Displays::mainDisplay() const
{
    for (const QVariant &display : m_displays) {
        if (display.toMap()["main"].toBool())
            return display.toMap()["name"].toString();
    }
    return {};
}
