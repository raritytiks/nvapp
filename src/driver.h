// Installed driver, version in the package sources, and what is new in it
#pragma once

#include <QObject>
#include <QVariant>

class Driver : public QObject {
    Q_OBJECT
    Q_PROPERTY(QString version READ version CONSTANT)
    Q_PROPERTY(QString module READ module CONSTANT)
    Q_PROPERTY(QString kernel READ kernel CONSTANT)
    Q_PROPERTY(QString offered READ offered NOTIFY offeredChanged)
    Q_PROPERTY(bool updateAvailable READ updateAvailable NOTIFY offeredChanged)
    Q_PROPERTY(QVariantList notes READ notes CONSTANT)
    Q_PROPERTY(bool canOpenUpdates READ canOpenUpdates CONSTANT)

public:
    explicit Driver(const QString &version, QObject *parent = nullptr);

    QString version() const { return m_version; }
    QString module() const { return m_module; }
    QString kernel() const;
    QString offered() const { return m_offered; }
    bool updateAvailable() const;
    QVariantList notes() const { return m_notes; }
    bool canOpenUpdates() const { return !m_updater.isEmpty(); }
    Q_INVOKABLE void openUpdates();

    static QVariantList parseChangelog(const QString &text, int releases); // for tests

signals:
    void offeredChanged();

private:
    QString m_version;
    QString m_module;
    QString m_offered;
    QString m_updater;
    QVariantList m_notes;
};
