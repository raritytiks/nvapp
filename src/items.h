// Items that are drawn by hand: they look the same with and without a GPU, and
// don't take video memory for effects away from the games.
#pragma once

#include <QColor>
#include <QImage>
#include <QQuickImageProvider>
#include <QQuickPaintedItem>
#include <QUrl>
#include <QtQml/qqmlregistration.h>

// A line over time. The newest value is at the right edge.
class TrendChart : public QQuickPaintedItem {
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(QVariantList values MEMBER m_values NOTIFY changed)
    Q_PROPERTY(int capacity MEMBER m_capacity NOTIFY changed)
    Q_PROPERTY(qreal maximum MEMBER m_maximum NOTIFY changed)
    Q_PROPERTY(qreal reference MEMBER m_reference NOTIFY changed)
    Q_PROPERTY(int gridLines MEMBER m_gridLines NOTIFY changed)
    Q_PROPERTY(QColor lineColor MEMBER m_lineColor NOTIFY changed)
    Q_PROPERTY(QColor gridColor MEMBER m_gridColor NOTIFY changed)
    Q_PROPERTY(QColor surfaceColor MEMBER m_surfaceColor NOTIFY changed)
    Q_PROPERTY(QColor referenceColor MEMBER m_referenceColor NOTIFY changed)

public:
    explicit TrendChart(QQuickItem *parent = nullptr);
    void paint(QPainter *painter) override;

signals:
    void changed();

private:
    QVariantList m_values;
    int m_capacity = 120;
    qreal m_maximum = 100;
    qreal m_reference = 0;
    int m_gridLines = 2;
    QColor m_lineColor, m_gridColor, m_surfaceColor, m_referenceColor;
};

// A picture that fills its area and has round corners. Loaded in the background.
class RoundedImage : public QQuickPaintedItem {
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(QUrl source READ source WRITE setSource NOTIFY sourceChanged)
    Q_PROPERTY(int radius MEMBER m_radius NOTIFY changed)
    Q_PROPERTY(qreal shade MEMBER m_shade NOTIFY changed) // darkness at the bottom, for text on it
    Q_PROPERTY(bool empty READ empty NOTIFY loaded)

public:
    explicit RoundedImage(QQuickItem *parent = nullptr);
    void paint(QPainter *painter) override;
    QUrl source() const { return m_source; }
    void setSource(const QUrl &source);
    bool empty() const { return m_image.isNull(); }

signals:
    void sourceChanged();
    void changed();
    void loaded();

private:
    QUrl m_source;
    QImage m_image;
    int m_radius = 0;
    qreal m_shade = 0;
};

// image://icon/<name>/<color>
class IconProvider : public QQuickImageProvider {
public:
    IconProvider() : QQuickImageProvider(QQuickImageProvider::Image) { }
    QImage requestImage(const QString &id, QSize *size, const QSize &requested) override;
};
