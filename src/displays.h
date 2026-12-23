// Displays of a KDE Plasma session, through kscreen-doctor
#pragma once

#include <QObject>
#include <QVariant>

class Displays : public QObject {
    Q_OBJECT
    Q_PROPERTY(bool supported READ supported CONSTANT)
    Q_PROPERTY(QVariantList displays READ displays NOTIFY changed)
    Q_PROPERTY(QString error READ error NOTIFY changed)
    // Strongest digital vibrance in percent, both ways
    Q_PROPERTY(int vibranceLimit READ vibranceLimit CONSTANT)

public:
    explicit Displays(QObject *parent = nullptr);

    bool supported() const { return !m_program.isEmpty(); }
    QVariantList displays() const { return m_displays; }
    QString error() const { return m_error; }

    Q_INVOKABLE void refresh();
    // changes: mode (id), vrr (never, automatic, always), hdr (bool), scale, brightness (0-1)
    Q_INVOKABLE void apply(const QString &display, const QVariantMap &changes);

    // Digital vibrance, 0 leaves the colors alone. The driver forgets it when
    // the computer restarts, so it is saved and set again at every login.
    int vibranceLimit() const { return 100; }
    Q_INVOKABLE void setVibrance(const QString &display, int percent);
    static void restoreVibrance();

    QString mainDisplay() const; // the connector, empty if unknown

    static QVariantList parse(const QByteArray &json); // for tests

signals:
    void changed();
    void applied(bool ok);

private:
    QString m_program;
    QVariantList m_displays;
    QString m_error;
};
