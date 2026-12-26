// The settings of the app: what there is to set, which values were chosen for
// all games and for single ones, and the files that games, the driver and the
// layer read them from.
#pragma once

#include <QJsonObject>
#include <QMap>
#include <QObject>
#include <QTimer>
#include <QVariant>

using Environment = QMap<QString, QString>;

// What some settings depend on
struct Computer {
    struct Card { QString name, uuid, pciId; }; // PCI id: vendor:device
    int architecture = 0; // the newest, NVML_DEVICE_ARCH_*
    QList<Card> cards {};
    bool gamescope = false;
};

class Profiles : public QObject {
    Q_OBJECT
    // Counts up with every change, for bindings on value() and isOwn()
    Q_PROPERTY(int revision READ revision NOTIFY changed)
    Q_PROPERTY(QVariantList groups READ groups CONSTANT)
    Q_PROPERTY(QVariantList programs READ programs NOTIFY changed)
    Q_PROPERTY(bool enabled READ enabled WRITE setEnabled NOTIFY enabledChanged)
    Q_PROPERTY(QString error READ error NOTIFY errorChanged)
    Q_PROPERTY(QString runCommand READ runCommand CONSTANT)

public:
    static constexpr const char *kGlobal = "global";

    explicit Profiles(const Computer &computer, QObject *parent = nullptr);

    int revision() const { return m_revision; }
    QVariantList groups() const { return m_groups; }
    QVariantList programs() const;
    bool enabled() const { return m_enabled; }
    void setEnabled(bool enabled);
    QString error() const { return m_error; }
    QString runCommand() const;

    // The value that applies: of the program, for all games, or the default
    Q_INVOKABLE QVariant value(const QString &profile, const QString &key) const;
    // What the profile of this game has on Windows, if that was imported
    Q_INVOKABLE QString reference(const QString &profile, const QString &key) const;
    Q_INVOKABLE bool isOwn(const QString &profile, const QString &key) const;
    Q_INVOKABLE int ownCount(const QString &profile) const;
    Q_INVOKABLE void set(const QString &profile, const QString &key, const QVariant &value);
    Q_INVOKABLE void reset(const QString &profile, const QString &key);
    Q_INVOKABLE void resetAll(const QString &profile);
    Q_INVOKABLE QString addProgram(const QUrl &file); // returns the id of the profile
    Q_INVOKABLE QString browseProgram(); // opens the system file dialog, returns the id of the profile
    Q_INVOKABLE void removeProgram(const QString &profile);
    // Settings of this profile that only arrive with the launch command
    Q_INVOKABLE QStringList launchSettings(const QString &profile) const;

    // The display that games start on, a connector such as DP-1
    void setMainDisplay(const QString &connector);

    // Programs that get the settings of a profile as well, by profile
    void setOtherPrograms(const QMap<QString, QStringList> &others);

    // For the files, and for tests
    Environment environment(const QString &profile, bool sessionOnly = false) const;
    QByteArray layerConfig() const;
    QByteArray driverProfiles() const;
    void writeFiles();

signals:
    void changed();
    void enabledChanged();
    void errorChanged();

private:
    void load();
    void save();
    void touch();
    QMap<QString, QString> targets() const;
    void setError(const QString &error);
    QVariant defaultValue(const QString &key) const;
    bool installLayer();
    void removeLayer();

    const Computer m_computer;
    QString m_mainDisplay;
    QMap<QString, QStringList> m_others;
    QJsonObject m_windows;
    QVariantList m_groups;
    QMap<QString, QVariantMap> m_settings; // by key
    QMap<QString, QVariantMap> m_values;   // by profile, then key
    QMap<QString, QString> m_names;        // of added programs
    QTimer m_writer;
    QString m_error;
    int m_revision = 0;
    bool m_enabled = false;
};
