#pragma once

#include <QImage>
#include <QQuickImageProvider>
#include <array>

// Cache the Off Air tile layers once, so software rendering draws one
// opaque image per frame instead of blending them across the entire screen.
class StaticBackgroundProvider final : public QQuickImageProvider {
public:
    explicit StaticBackgroundProvider(const QString &appRoot);
    QImage requestImage(const QString &id, QSize *size, const QSize &requestedSize) override;

private:
    std::array<QImage, 12> m_frames;
};
