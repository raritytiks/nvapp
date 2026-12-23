// Installed Steam games with their pictures, and the games that run right now
#pragma once

#include <QHash>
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
    // True if the launch options of the game in Steam contain nvapp-run
    Q_INVOKABLE QStringList launchOverrides(const QString &profile) const;
    Q_INVOKABLE bool usesRunCommand(const QString &profile) const;

signals:
    void libraryChanged();
    void runningChanged();

private:
    void readSessions();

    QVariantList m_library;
    QVariantList m_running;
    QHash<QString, QString> m_names;       // by Steam app id
    QHash<QString, QString> m_launch;      // launch options by Steam app id
    QTimer m_timer;
    bool m_active = true;
};

// Valve's text format: nested blocks of quoted keys and values
QVariantMap parseVdf(const QByteArray &text);
