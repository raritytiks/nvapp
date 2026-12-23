// Live values of the graphics card, and the tuning through the root helper
#pragma once

#include "nvml.h"
#include "profiles.h"

#include <QObject>
#include <QProcess>
#include <QTimer>
#include <QVariant>

class Gpu : public QObject {
    Q_OBJECT
    Q_PROPERTY(bool available READ available CONSTANT)
    Q_PROPERTY(QString error READ error CONSTANT)
    Q_PROPERTY(QVariantList cards READ cards CONSTANT)
    Q_PROPERTY(int current READ current WRITE setCurrent NOTIFY infoChanged)
    Q_PROPERTY(QVariantMap info READ info NOTIFY infoChanged)
    Q_PROPERTY(QVariantMap status READ status NOTIFY statusChanged)
    Q_PROPERTY(QVariantMap history READ history NOTIFY statusChanged)
    Q_PROPERTY(QVariantMap tuning READ tuning NOTIFY tuningChanged)
    Q_PROPERTY(bool applying READ applying NOTIFY applyingChanged)
    Q_PROPERTY(bool active MEMBER m_active WRITE setActive)

public:
    static constexpr int kSamples = 120; // one for each second

    explicit Gpu(QObject *parent = nullptr);

    bool available() const { return m_nvml.ok(); }
    QString error() const { return QString::fromStdString(m_nvml.error()); }
    Computer computer() const;
    QString driverVersion() const { return QString::fromStdString(m_nvml.driverVersion()); }

    QVariantList cards() const;
    int current() const { return m_current; }
    void setCurrent(int index);
    QVariantMap info() const;
    QVariantMap status() const { return m_status; }
    QVariantMap history() const { return m_history; }
    QVariantMap tuning() const;
    bool applying() const { return m_helper.state() != QProcess::NotRunning; }
    void setActive(bool active);

    // values: power, core, memory, temperature, fan (-1 for automatic)
    Q_INVOKABLE void apply(const QVariantMap &values, bool atEveryStart);
    Q_INVOKABLE void forget();

signals:
    void infoChanged();
    void statusChanged();
    void tuningChanged();
    void applyingChanged();
    void applied(bool ok, const QString &message);

private:
    void sample();
    void runHelper(const QStringList &arguments);

    Nvml m_nvml;
    QTimer m_timer;
    QProcess m_helper;
    QVariantMap m_status;
    QVariantMap m_history;
    int m_current = 0;
    bool m_active = true;
};
