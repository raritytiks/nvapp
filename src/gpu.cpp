#include "gpu.h"

#include "paths.h"

#include <QStandardPaths>

namespace {

// What keeps the clocks down (nvmlClocksEventReason*)
QString limitedBy(quint64 reasons)
{
    if (reasons & (0x20 | 0x40))
        return "temperature";
    if (reasons & (0x4 | 0x80))
        return "power";
    if (reasons & 0x8)
        return "hardware";
    if (reasons & 0x1)
        return "idle";
    return "none";
}

QVariantMap range(const std::optional<int> &value, Range r)
{
    return {{"value", value.value_or(0)}, {"from", r.min}, {"to", r.max},
            {"available", value.has_value() && r.valid()}};
}

} // namespace

Gpu::Gpu(QObject *parent) : QObject(parent)
{
    connect(&m_timer, &QTimer::timeout, this, &Gpu::sample);
    connect(&m_helper, &QProcess::stateChanged, this, &Gpu::applyingChanged);
    connect(&m_helper, &QProcess::finished, this, [this](int code, QProcess::ExitStatus status) {
        const QString message = QString::fromUtf8(m_helper.readAllStandardError()).trimmed();
        emit tuningChanged();
        // 126: the password dialog was closed, 127: pkexec could not ask
        if (status != QProcess::NormalExit)
            emit applied(false, "The helper stopped unexpectedly.");
        else if (code == 126)
            emit applied(false, "Not changed: the password was not entered.");
        else
            emit applied(code == 0, message);
    });
    connect(&m_helper, &QProcess::errorOccurred, this, [this](QProcess::ProcessError error) {
        if (error == QProcess::FailedToStart)
            emit applied(false, "pkexec is missing. It is part of polkit.");
    });
    if (m_nvml.ok()) {
        sample();
        m_timer.start(1000);
    }
}

Computer Gpu::computer() const
{
    Computer computer;
    for (int i = 0; i < m_nvml.count(); ++i) {
        const GpuInfo info = m_nvml.info(i);
        computer.architecture = std::max(computer.architecture, info.architecture);
        computer.cards << Computer::Card {QString::fromStdString(info.name), QString::fromStdString(info.uuid),
                                          QString::fromStdString(info.pciId)};
    }
    computer.gamescope = !QStandardPaths::findExecutable("gamescope").isEmpty();
    return computer;
}

QVariantList Gpu::cards() const
{
    QVariantList list;
    for (int i = 0; i < m_nvml.count(); ++i)
        list << QString::fromStdString(m_nvml.info(i).name);
    return list;
}

void Gpu::setCurrent(int index)
{
    if (index == m_current || index < 0 || index >= m_nvml.count())
        return;
    m_current = index;
    m_history.clear();
    emit infoChanged();
    emit tuningChanged();
    sample();
}

void Gpu::setActive(bool active)
{
    m_active = active;
    if (!m_nvml.ok())
        return;
    if (active) {
        sample();
        m_timer.start(1000);
    } else {
        m_timer.stop();
    }
}

QVariantMap Gpu::info() const
{
    if (!m_nvml.ok())
        return {};
    const GpuInfo i = m_nvml.info(m_current);
    return {
        {"name", QString::fromStdString(i.name)},
        {"vbios", QString::fromStdString(i.vbios)},
        {"maxCoreClock", i.maxCoreClock},
        {"maxMemoryClock", i.maxMemoryClock},
        {"maxPcie", QStringLiteral("PCIe %1.0 x%2").arg(i.maxPcieGeneration).arg(i.maxPcieWidth)},
        {"resizableBar", i.resizableBar},
        {"fans", i.fans},
    };
}

void Gpu::sample()
{
    const GpuStatus s = m_nvml.status(m_current);
    constexpr double kGiB = 1024.0 * 1024 * 1024;
    m_status = {
        {"load", s.load},
        {"temperature", s.temperature},
        {"power", s.power},
        {"powerLimit", s.powerLimit},
        {"memoryUsed", double(s.memoryUsed) / kGiB},
        {"memoryTotal", double(s.memoryTotal) / kGiB},
        {"coreClock", s.coreClock},
        {"memoryClock", s.memoryClock},
        {"fan", s.fan},
        {"performanceState", s.performanceState},
        {"powerMizer", s.powerMizer},
        {"pcie", QStringLiteral("PCIe %1.0 x%2").arg(s.pcieGeneration).arg(s.pcieWidth)},
        {"limitedBy", limitedBy(s.throttleReasons)},
    };
    const auto add = [this](const char *name, double value) {
        QVariantList list = m_history.value(name).toList();
        list << value;
        while (list.size() > kSamples)
            list.removeFirst();
        m_history[name] = list;
    };
    add("load", s.load);
    add("temperature", s.temperature);
    add("power", s.power);
    add("coreClock", s.coreClock);
    add("memory", double(s.memoryUsed) / kGiB);
    add("fan", std::max(s.fan, 0));
    emit statusChanged();
}

QVariantMap Gpu::tuning() const
{
    if (!m_nvml.ok())
        return {};
    const GpuTuning t = m_nvml.tuning(m_current);
    QVariantMap power = range(t.powerLimit, t.powerRange);
    power["default"] = t.powerDefault;
    QVariantMap core = range(t.coreOffset, t.coreRange);
    core["default"] = 0;
    QVariantMap memory = range(t.memoryOffset, t.memoryRange);
    memory["default"] = 0;
    const QVariantMap temperature = range(t.temperatureTarget, t.temperatureRange);
    const QVariantMap fan {{"value", t.fanSpeed.value_or(-1)}, {"from", t.fanRange.min},
                           {"to", t.fanRange.max}, {"available", t.fanRange.valid()},
                           {"default", -1}};
    return {{"power", power}, {"core", core}, {"memory", memory}, {"temperature", temperature},
            {"fan", fan}};
}

void Gpu::apply(const QVariantMap &values, bool atEveryStart)
{
    QStringList arguments {atEveryStart ? "save" : "apply",
                           QString::fromStdString(m_nvml.info(m_current).uuid)};
    for (auto it = values.begin(); it != values.end(); ++it) {
        const int value = it->toInt();
        arguments << it.key() + "=" + (it.key() == "fan" && value < 0 ? QStringLiteral("auto")
                                                                      : QString::number(value));
    }
    runHelper(arguments);
}

void Gpu::forget() { runHelper({"forget"}); }

void Gpu::runHelper(const QStringList &arguments)
{
    if (applying())
        return;
    const QString helper = paths::library("nvapp-helper");
    if (helper.isEmpty()) {
        emit applied(false, "The helper is missing from this installation.");
        return;
    }
    m_helper.start("pkexec", QStringList {helper} + arguments);
}
