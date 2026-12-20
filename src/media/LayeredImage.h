#pragma once

#include <QImage>
#include <QRect>
#include <QStringList>
#include <QVector>

#include <memory>

namespace openvegas::media {

inline constexpr char kImageLayerMarker[] = "#imagelayer:";

bool isLayeredImageFile(const QString& path);
bool isImageLayerPath(const QString& path);
QString imageLayerSource(const QString& path);
QString imageLayerPath(const QString& source, int index);

struct ImageLayer
{
    QString name;
    QRect bounds;
    QString blendMode = QStringLiteral("Normal");
    int parent = -1;
    double opacity = 1.0;
    bool visible = true;
    bool group = false;
};

class LayeredImageDocument
{
public:
    QSize size() const { return m_size; }
    // Top to bottom, with a group before its children.
    const QVector<ImageLayer>& layers() const { return m_layers; }
    const QStringList& notes() const { return m_notes; }
    QImage layerImage(int index) const;
    QImage compositeImage() const;

private:
    friend struct LayeredImageReader;
    struct Data;
    std::shared_ptr<const Data> m_data;
    QSize m_size;
    QVector<ImageLayer> m_layers;
    QStringList m_notes;
};

std::shared_ptr<const LayeredImageDocument> openLayeredImage(const QString& path);
const ImageLayer* imageLayerForPath(const LayeredImageDocument& document, const QString& path);
QImage readLayeredStill(const QString& path);

} // namespace openvegas::media
