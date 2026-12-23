#include "items.h"

#include <QFile>
#include <QImageReader>
#include <QLinearGradient>
#include <QPainter>
#include <QPainterPath>
#include <QPointer>
#include <QSvgRenderer>
#include <QThreadPool>

#include <algorithm>

TrendChart::TrendChart(QQuickItem *parent) : QQuickPaintedItem(parent)
{
    setAntialiasing(true);
    connect(this, &TrendChart::changed, this, [this] { update(); });
}

void TrendChart::paint(QPainter *painter)
{
    const qreal w = width(), h = height();
    painter->setRenderHint(QPainter::Antialiasing, false);
    painter->setPen(QPen(m_gridColor, 1));
    for (int i = 0; i <= m_gridLines; ++i) {
        const int y = int(std::round((h - 1) * i / m_gridLines));
        painter->drawLine(0, y, int(w), y);
    }
    painter->setRenderHint(QPainter::Antialiasing);
    if (m_values.isEmpty() || m_maximum <= 0 || m_capacity < 2)
        return;

    constexpr qreal kInset = 5; // room for the dot at the newest value
    const auto point = [&](qsizetype i) {
        const qreal part = std::clamp(m_values[i].toReal() / m_maximum, 0.0, 1.0);
        const qreal x = qreal(i + m_capacity - m_values.size()) / (m_capacity - 1);
        return QPointF(x * (w - kInset), 1 + (1 - part) * (h - 2));
    };
    QPainterPath line(point(0));
    for (qsizetype i = 1; i < m_values.size(); ++i)
        line.lineTo(point(i));
    QPainterPath area = line;
    area.lineTo(point(m_values.size() - 1).x(), h);
    area.lineTo(point(0).x(), h);
    QColor wash = m_lineColor;
    wash.setAlphaF(0.12f);
    painter->fillPath(area, wash);

    if (m_reference > 0) {
        QPen pen(m_referenceColor, 1.5);
        pen.setDashPattern({4, 2.7});
        painter->setPen(pen);
        const qreal y = 1 + (1 - std::min(m_reference / m_maximum, 1.0)) * (h - 2);
        painter->drawLine(QPointF(0, y), QPointF(w, y));
    }

    painter->setPen(QPen(m_lineColor, 2, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
    painter->setBrush(Qt::NoBrush);
    painter->drawPath(line);
    painter->setPen(QPen(m_surfaceColor, 2));
    painter->setBrush(m_lineColor);
    painter->drawEllipse(point(m_values.size() - 1), 4.5, 4.5);
}

RoundedImage::RoundedImage(QQuickItem *parent) : QQuickPaintedItem(parent)
{
    setAntialiasing(true);
    connect(this, &RoundedImage::changed, this, [this] { update(); });
}

void RoundedImage::setSource(const QUrl &source)
{
    if (source == m_source)
        return;
    m_source = source;
    emit sourceChanged();
    if (!m_image.isNull()) {
        m_image = {};
        emit loaded();
        update();
    }
    if (source.isEmpty())
        return;
    QThreadPool::globalInstance()->start([self = QPointer(this), source] {
        QImageReader reader(source.isLocalFile() ? source.toLocalFile() : source.toString());
        // Large pictures are never shown in full size
        if (const QSize size = reader.size(); size.width() > 1400)
            reader.setScaledSize(size.scaled(1400, 1400, Qt::KeepAspectRatio));
        const QImage image = reader.read();
        QMetaObject::invokeMethod(qApp, [self, source, image] {
            if (!self || self->m_source != source)
                return;
            self->m_image = image;
            emit self->loaded();
            self->update();
        });
    });
}

void RoundedImage::paint(QPainter *painter)
{
    if (m_image.isNull())
        return;
    const QRectF target = boundingRect();
    const QSizeF fit = target.size().scaled(m_image.size(), Qt::KeepAspectRatio);
    const QRectF part((m_image.width() - fit.width()) / 2, (m_image.height() - fit.height()) / 2,
                      fit.width(), fit.height());
    QPainterPath shape;
    shape.addRoundedRect(target, m_radius, m_radius);
    painter->setRenderHints(QPainter::Antialiasing | QPainter::SmoothPixmapTransform);

    // A clip path has hard edges, a brush does not
    const qreal ratio = painter->device()->devicePixelRatio();
    QImage scaled = m_image.copy(part.toRect()).scaled((target.size() * ratio).toSize(),
                                                       Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
    QBrush brush(scaled);
    brush.setTransform(QTransform::fromScale(1 / ratio, 1 / ratio));
    painter->fillPath(shape, brush);
    if (m_shade > 0) {
        QLinearGradient gradient(target.topLeft(), target.bottomLeft());
        gradient.setColorAt(0.1, QColor(0, 0, 0, int(255 * m_shade * 0.15)));
        gradient.setColorAt(1, QColor(0, 0, 0, int(255 * m_shade)));
        painter->fillPath(shape, gradient);
    }
}

QImage IconProvider::requestImage(const QString &id, QSize *size, const QSize &requested)
{
    const QString name = id.section('/', 0, 0);
    const QString color = id.section('/', 1);
    QFile file(":/nvapp/icons/" + name + ".svg");
    if (!file.open(QIODevice::ReadOnly))
        return {};
    // A color with transparency comes as aarrggbb
    QByteArray svg = file.readAll();
    svg.replace("currentColor", ("#" + color.right(6)).toUtf8());
    const QSize pixels = requested.isValid() ? requested : QSize(48, 48);
    QImage image(pixels, QImage::Format_ARGB32_Premultiplied);
    image.fill(Qt::transparent);
    QPainter painter(&image);
    QSvgRenderer(svg).render(&painter);
    *size = pixels;
    return image;
}
