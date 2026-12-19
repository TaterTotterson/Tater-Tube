#include "StaticBackgroundProvider.h"
#include <QBrush>
#include <QPainter>
#include <numeric>

StaticBackgroundProvider::StaticBackgroundProvider(const QString &appRoot)
    : QQuickImageProvider(QQuickImageProvider::Image)
{
    const QImage noise(appRoot + "/assets/images/static-noise-strip.png");
    const QImage scanlines(appRoot + "/assets/images/static-scanlines.png");
    if (noise.isNull() || scanlines.isNull() || noise.width() % m_frames.size() != 0)
        return;
    const int width = noise.width() / int(m_frames.size());
    const int height = noise.height();
    const QSize tileSize(std::lcm(width, scanlines.width()), std::lcm(height, scanlines.height()));
    if (width <= 0 || height <= 0 || tileSize.width() > 2048 || tileSize.height() > 2048)
        return;
    for (int index = 0; index < int(m_frames.size()); ++index) {
        QImage tile(tileSize, QImage::Format_RGB32);
        tile.fill(QColor("#030303"));
        QPainter painter(&tile);
        painter.setOpacity(0.82);
        painter.fillRect(tile.rect(), QBrush(noise.copy(index * width, 0, width, height)));
        painter.setOpacity(0.20);
        // Image.Tile centers its pattern. The larger fine-noise image in
        // the original view cancels its horizontal offset and leaves h/6
        // vertically, relative to the coarse tile.
        painter.setBrushOrigin(0, height / 6);
        painter.fillRect(tile.rect(), QBrush(noise.copy(((index + 5) % 12) * width, 0, width, height)));
        painter.setBrushOrigin(0, (height - scanlines.height()) / 2);
        painter.setOpacity(0.68);
        painter.fillRect(tile.rect(), QBrush(scanlines));
        painter.setOpacity(0.16);
        painter.fillRect(tile.rect(), Qt::black);
        painter.end();
        m_frames[index] = tile;
    }
}

QImage StaticBackgroundProvider::requestImage(const QString &id, QSize *size,
                                             const QSize &requestedSize)
{
    Q_UNUSED(requestedSize);
    bool valid = false;
    const int index = id.mid(8).toInt(&valid);
    const QImage image = id.startsWith("off-air/") && valid && index >= 0 && index < 12
        ? m_frames[index] : QImage();
    if (size)
        *size = image.size();
    return image;
}
