#include "driver.h"

#include <QFile>
#include <QProcess>
#include <QRegularExpression>
#include <QStandardPaths>
#include <QSysInfo>
#include <QVersionNumber>

Driver::Driver(const QString &version, QObject *parent) : QObject(parent), m_version(version)
{
    QFile proc("/proc/driver/nvidia/version");
    if (proc.open(QIODevice::ReadOnly)) {
        const auto version = proc.readAll();
        if (version.contains("nvdriver clean-room Rust"))
            m_module = "nvdriver (nvidia_rs)";
        else
            m_module = version.contains("Open Kernel Module") ? "Open kernel module"
                                                              : "Proprietary kernel module";
    }
    for (const char *path : {"/usr/share/doc/nvidia/NVIDIA_Changelog",
                             "/usr/share/doc/NVIDIA_GLX-1.0/NVIDIA_Changelog",
                             "/usr/share/doc/nvidia-driver/NVIDIA_Changelog"}) {
        QFile file(path);
        if (file.open(QIODevice::ReadOnly)) {
            m_notes = parseChangelog(QString::fromUtf8(file.read(256 * 1024)), 4);
            break;
        }
    }

    m_updater = QStandardPaths::findExecutable("pamac-manager");
    if (m_updater.isEmpty())
        m_updater = QStandardPaths::findExecutable("plasma-discover");

    const QString pacman = QStandardPaths::findExecutable("pacman");
    if (pacman.isEmpty())
        return;
    auto *process = new QProcess(this);
    process->setEnvironment(QProcess::systemEnvironment() << "LC_ALL=C");
    connect(process, &QProcess::finished, this, [this, process] {
        static const QRegularExpression line("^Version\\s*:\\s*(?:\\d+:)?([\\d.]+)",
                                             QRegularExpression::MultilineOption);
        m_offered = line.match(QString::fromUtf8(process->readAllStandardOutput())).captured(1);
        process->deleteLater();
        emit offeredChanged();
    });
    process->start(pacman, {"-Si", "nvidia-utils"});
}

QString Driver::kernel() const { return "Linux " + QSysInfo::kernelVersion(); }

bool Driver::updateAvailable() const
{
    return QVersionNumber::fromString(m_offered) > QVersionNumber::fromString(m_version);
}

void Driver::openUpdates()
{
    QProcess::startDetached(m_updater, m_updater.endsWith("pamac-manager")
                                           ? QStringList {"--updates"}
                                           : QStringList {"--mode", "Update"});
}

QVariantList Driver::parseChangelog(const QString &text, int releases)
{
    static const QRegularExpression head("^(\\d{4}-\\d\\d-\\d\\d) version ([\\d.]+)");
    QVariantList result;
    QString date, version, item;
    QStringList items;
    const auto finishItem = [&] {
        if (!item.isEmpty())
            items << item.simplified();
        item.clear();
    };
    const auto finishRelease = [&] {
        finishItem();
        if (!items.isEmpty())
            result << QVariantMap {{"date", date}, {"version", version}, {"items", items}};
        items.clear();
    };
    for (const QString &line : text.split('\n')) {
        if (const auto match = head.match(line); match.hasMatch()) {
            finishRelease();
            if (result.size() >= releases)
                return result;
            date = match.captured(1);
            version = match.captured(2);
        } else if (line.startsWith("    * ")) {
            finishItem();
            item = line.mid(6);
        } else if (!item.isEmpty() && line.startsWith("      ")) {
            item += ' ' + line.trimmed();
        } else if (!line.trimmed().isEmpty()) {
            finishItem();
        }
    }
    finishRelease();
    return result;
}
