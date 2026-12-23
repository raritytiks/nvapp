#include "displays.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QMap>
#include <QProcess>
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
