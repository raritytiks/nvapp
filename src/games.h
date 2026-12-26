// Installed games of Steam and other launchers with their pictures, and the games that run right now
#pragma once

#include <QHash>
#include <QMap>
#include <QObject>
#include <QTimer>
#include <QVariant>

class Games : public QObject {
    Q_OBJECT
    Q_PROPERTY(QVariantList library READ library NOTIFY libraryChanged)
    Q_PROPERTY(QVariantList running READ running NOTIFY runningChanged)
    Q_PROPERTY(bool active MEMBER m_active WRITE setActive)

public:
    explicit Games(QObject *parent = nullptr);

    QVariantList library() const { return m_library; }
    QVariantList running() const { return m_running; }
    void setActive(bool active);

    Q_INVOKABLE void refresh();
    Q_INVOKABLE QStringList launchOverrides(const QString &profile) const;
    // True if the launcher starts the game with nvapp-run
    Q_INVOKABLE bool usesRunCommand(const QString &profile) const;

    // Other programs that belong to a game, by profile
    QMap<QString, QStringList> otherPrograms() const { return m_others; }

signals:
    void libraryChanged();
    void runningChanged();

private:
    void readSteam(const QString &root);
    void readLaunchers(const QString &steam);
    void readSessions();
    QString profileOf(const QString &steamAppId, const QString &process) const;

    QVariantList m_library;
    QVariantList m_running;
    QHash<QString, QString> m_names;       // by profile
    QHash<QString, QString> m_launch;      // launch options by profile
    QHash<QString, QString> m_programs;    // profiles by program, in lower case
    QMap<QString, QStringList> m_others;
    QTimer m_timer;
    bool m_active = true;
};

// Valve's text format: nested blocks of quoted keys and values
QVariantMap parseVdf(const QByteArray &text);
