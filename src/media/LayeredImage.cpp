#include "media/LayeredImage.h"

#include <QBuffer>
#include <QCoreApplication>
#include <QDateTime>
#include <QDomDocument>
#include <QFile>
#include <QFileInfo>
#include <QHash>
#include <QImageReader>
#include <QMutex>
#include <QPainter>
#include <QSvgRenderer>
#include <QtEndian>
#include <zlib.h>

#include <algorithm>
#include <cmath>

namespace openvegas::media {
namespace {

constexpr qint64 kXmlLimit = 16 * 1024 * 1024;
constexpr qint64 kEntryLimit = 512 * 1024 * 1024;
constexpr int kMaxLayers = 10000;
constexpr qint64 kMaxPixels = 100 * 1024 * 1024;
constexpr auto kInkscape = "http://www.inkscape.org/namespaces/inkscape";

bool validSize(const QSize& size)
{
    return !size.isEmpty() && qint64(size.width()) * size.height() <= kMaxPixels;
}

QString message(const char* text)
{
    return QCoreApplication::translate("LayeredImage", text);
}

quint16 u16(const QByteArray& data, int at) { return qFromLittleEndian<quint16>(data.constData() + at); }
quint32 u32(const QByteArray& data, int at) { return qFromLittleEndian<quint32>(data.constData() + at); }

struct ZipEntry
{
    quint32 offset, packedSize, size, crc;
    quint16 method;
};

// OpenRaster uses a ZIP container. Index its directory once and read only the
// requested member. Offsets and sizes come from the directory, including
// for entries written with a data descriptor after their compressed data.
QHash<QString, ZipEntry> zipDirectory(const QString& path)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) return {};
    const qint64 tailSize = qMin<qint64>(file.size(), 65535 + 22);
    if (!file.seek(file.size() - tailSize)) return {};
    const QByteArray tail = file.read(tailSize);
    int end = int(tail.size()) - 22;
    for (; end >= 0; --end)
        if (u32(tail, end) == 0x06054b50 && end + 22 + u16(tail, end + 20) == tail.size()) break;
    if (end < 0 || u16(tail, end + 4) || u16(tail, end + 6)) return {};
    const quint16 count = u16(tail, end + 10);
    const qint64 directoryOffset = u32(tail, end + 16);
    const qint64 directorySize = u32(tail, end + 12);
    if (count > kMaxLayers + 32 || directorySize > kXmlLimit
        || directoryOffset + directorySize > file.size() - tailSize + end
        || !file.seek(directoryOffset)) return {};
    const QByteArray directory = file.read(directorySize);
    QHash<QString, ZipEntry> entries;
    qsizetype at = 0;
    for (int i = 0; i < count; ++i) {
        if (at + 46 > directory.size() || u32(directory, int(at)) != 0x02014b50) return {};
        const int base = int(at);
        const int nameLength = u16(directory, base + 28);
        at += 46 + nameLength + u16(directory, base + 30) + u16(directory, base + 32);
        if (at > directory.size()) return {};
        const quint16 flags = u16(directory, base + 8);
        const ZipEntry entry{u32(directory, base + 42), u32(directory, base + 20),
                             u32(directory, base + 24), u32(directory, base + 16),
                             u16(directory, base + 10)};
        if ((flags & 1) || u16(directory, base + 34) || entry.offset >= directoryOffset
            || (entry.method != 0 && entry.method != 8)) continue;
        const QString name = QString::fromUtf8(directory.constData() + base + 46, nameLength);
        if (entries.contains(name)) return {};
        entries.insert(name, entry);
    }
    return entries;
}

QByteArray zipMember(const QString& path, const QHash<QString, ZipEntry>& entries,
                     const QString& name, qint64 limit)
{
    const auto found = entries.constFind(name);
    if (found == entries.cend()) return {};
    const ZipEntry& entry = found.value();
    if (entry.size > limit || entry.packedSize > kEntryLimit) return {};
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly) || !file.seek(entry.offset)) return {};
    const QByteArray header = file.read(30);
    if (header.size() != 30 || u32(header, 0) != 0x04034b50) return {};
    const qint64 offset = qint64(entry.offset) + 30 + u16(header, 26) + u16(header, 28);
    if (offset + entry.packedSize > file.size() || !file.seek(offset)) return {};
    QByteArray packed = file.read(entry.packedSize);
    if (packed.size() != entry.packedSize) return {};
    QByteArray bytes;
    if (entry.method == 0) {
        if (entry.packedSize != entry.size) return {};
        bytes = std::move(packed);
    } else {
        bytes.resize(entry.size);
        z_stream stream{};
        stream.next_in = reinterpret_cast<Bytef*>(packed.data());
        stream.avail_in = entry.packedSize;
        stream.next_out = reinterpret_cast<Bytef*>(bytes.data());
        stream.avail_out = entry.size;
        if (inflateInit2(&stream, -MAX_WBITS) != Z_OK) return {};
        const int status = inflate(&stream, Z_FINISH);
        inflateEnd(&stream);
        if (status != Z_STREAM_END || stream.total_out != entry.size) return {};
    }
    return crc32(0, reinterpret_cast<const Bytef*>(bytes.constData()), entry.size) == entry.crc ? bytes : QByteArray();
}

using Blend = QPair<const char*, QPainter::CompositionMode>;
const QHash<QString, Blend>& blendModes()
{
    using P = QPainter;
    static const QHash<QString, Blend> modes{
        {"src-over", {"Normal", P::CompositionMode_SourceOver}},
        {"normal", {"Normal", P::CompositionMode_SourceOver}},
        {"plus", {"Add", P::CompositionMode_Plus}},
        {"multiply", {"Multiply", P::CompositionMode_Multiply}},
        {"screen", {"Screen", P::CompositionMode_Screen}},
        {"overlay", {"Overlay", P::CompositionMode_Overlay}},
        {"darken", {"Darken", P::CompositionMode_Darken}},
        {"lighten", {"Lighten", P::CompositionMode_Lighten}},
        {"color-dodge", {"Color Dodge", P::CompositionMode_ColorDodge}},
        {"color-burn", {"Color Burn", P::CompositionMode_ColorBurn}},
        {"hard-light", {"Hard Light", P::CompositionMode_HardLight}},
        {"soft-light", {"Soft Light", P::CompositionMode_SoftLight}},
        {"difference", {"Difference", P::CompositionMode_Difference}},
        {"exclusion", {"Exclusion", P::CompositionMode_Exclusion}}
    };
    return modes;
}

double opacity(const QString& text)
{
    bool ok = false;
    const double value = text.toDouble(&ok);
    return ok && std::isfinite(value) ? qBound(0., value, 1.) : 1.;
}

QString svgProperty(const QDomElement& el, const QString& property)
{
    QString value = el.attribute(property);
    const QStringList declarations = el.attribute(QStringLiteral("style")).split(QLatin1Char(';'));
    for (const QString& declaration : declarations) {
        const qsizetype colon = declaration.indexOf(QLatin1Char(':'));
        if (colon >= 0 && declaration.left(colon).trimmed() == property)
            value = declaration.mid(colon + 1).trimmed();
    }
    return value;
}

void clearLayerAppearance(QDomElement el)
{
    const QStringList properties{"display", "visibility", "opacity", "mix-blend-mode"};
    for (const QString& name : properties) el.removeAttribute(name);
    QStringList kept;
    for (const QString& declaration : el.attribute(QStringLiteral("style")).split(QLatin1Char(';'))) {
        const qsizetype colon = declaration.indexOf(QLatin1Char(':'));
        if (colon >= 0 && !properties.contains(declaration.left(colon).trimmed())) kept.append(declaration);
    }
    if (kept.isEmpty()) el.removeAttribute(QStringLiteral("style"));
    else el.setAttribute(QStringLiteral("style"), kept.join(QLatin1Char(';')));
}

bool svgLayer(const QDomElement& el)
{
    return el.localName() == QLatin1String("g")
        && el.attributeNS(QLatin1String(kInkscape), QStringLiteral("groupmode")) == QLatin1String("layer");
}

bool svgArtwork(const QDomElement& el)
{
    static const QStringList resources{"defs", "namedview", "metadata", "title", "desc", "style"};
    return !resources.contains(el.localName());
}

QVector<QDomElement> children(const QDomElement& el)
{
    QVector<QDomElement> result;
    for (auto child = el.firstChildElement(); !child.isNull(); child = child.nextSiblingElement())
        result.append(child);
    return result;
}

QImage renderSvg(const QByteArray& bytes, const QSize& size)
{
    QSvgRenderer renderer(bytes);
    if (!renderer.isValid()) return {};
    QImage image(size, QImage::Format_ARGB32_Premultiplied);
    if (!image.isNull()) {
        image.fill(Qt::transparent);
        QPainter painter(&image);
        renderer.render(&painter);
    }
    return image;
}

int layerIndex(const QString& path)
{
    const auto at = path.lastIndexOf(QLatin1String(kImageLayerMarker));
    if (at < 0) return -1;
    bool ok = false;
    const int index = path.mid(at + qstrlen(kImageLayerMarker)).toInt(&ok);
    return ok && index >= 0 ? index : -1;
}

} // namespace

struct LayeredImageDocument::Data
{
    struct LayerSource {
        QString member;
        QVector<int> svgPath;
        int first = -1;
        int last = -1;
        QPainter::CompositionMode mode = QPainter::CompositionMode_SourceOver;
    };
    QString file;
    QHash<QString, ZipEntry> zip;
    QByteArray svg;
    QVector<LayerSource> sources;
};

struct LayeredImageReader
{
    LayeredImageDocument doc;
    std::shared_ptr<LayeredImageDocument::Data> data = std::make_shared<LayeredImageDocument::Data>();

    void note(const QString& text)
    {
        if (!doc.m_notes.contains(text)) doc.m_notes.append(text);
    }

    int add(ImageLayer layer, LayeredImageDocument::Data::LayerSource source, QString blend = {})
    {
        if (doc.m_layers.size() >= kMaxLayers) return -1;
        if (!blend.isEmpty()) {
            if (blend.startsWith(QLatin1String("svg:"))) blend.remove(0, 4);
            const auto mapped = blendModes().constFind(blend);
            if (mapped == blendModes().cend()) {
                note(message("Blend mode “%1” was replaced with Normal.").arg(blend));
            } else {
                layer.blendMode = QString::fromLatin1(mapped->first);
                source.mode = mapped->second;
            }
        }
        const int index = doc.m_layers.size();
        doc.m_layers.append(std::move(layer));
        data->sources.append(std::move(source));
        return index;
    }

    void readOraStack(const QDomElement& stack, int parent, QPoint offset, int depth)
    {
        if (depth > 32) {
            note(message("Some groups were too deeply nested to import."));
            return;
        }
        for (auto child = stack.firstChildElement(); !child.isNull(); child = child.nextSiblingElement()) {
            if (doc.m_layers.size() >= kMaxLayers) {
                note(message("The image has too many layers to import."));
                return;
            }
            const bool group = child.tagName() == QLatin1String("stack");
            if (!group && child.tagName() != QLatin1String("layer")) continue;
            ImageLayer layer;
            layer.group = group;
            layer.parent = parent;
            layer.name = child.attribute(QStringLiteral("name"), group ? message("Group") : message("Layer"));
            layer.visible = child.attribute(QStringLiteral("visibility")) != QLatin1String("hidden");
            layer.opacity = opacity(child.attribute(QStringLiteral("opacity")));
            const auto coordinate = [&](const char* name, int origin) {
                const qint64 value = qint64(origin) + child.attribute(QLatin1String(name)).toInt();
                return int(std::clamp<qint64>(value, -100000000, 100000000));
            };
            const QPoint position(coordinate("x", offset.x()), coordinate("y", offset.y()));
            QString blend = child.attribute(QStringLiteral("composite-op"), QStringLiteral("svg:src-over"));
            if (group) {
                if (blend != QLatin1String("svg:src-over") || layer.opacity != 1.0)
                    note(message("Group opacity and isolated group blending may render differently."));
                const int index = add(std::move(layer), {});
                readOraStack(child, index, position, depth + 1);
                continue;
            }
            LayeredImageDocument::Data::LayerSource source;
            source.member = child.attribute(QStringLiteral("src"));
            QByteArray bytes = zipMember(data->file, data->zip, source.member, kEntryLimit);
            QBuffer buffer(&bytes);
            QImageReader reader(&buffer, "png");
            const QSize size = reader.size();
            if (!validSize(size)) {
                note(message("Could not read the image for layer “%1”.").arg(layer.name));
                continue;
            }
            layer.bounds = QRect(position, size);
            add(std::move(layer), std::move(source), blend);
        }
    }

    bool readOra()
    {
        data->zip = zipDirectory(data->file);
        if (zipMember(data->file, data->zip, QStringLiteral("mimetype"), 64) != "image/openraster") return false;
        QDomDocument xml;
        if (!xml.setContent(zipMember(data->file, data->zip, QStringLiteral("stack.xml"), kXmlLimit))) return false;
        const auto image = xml.documentElement();
        if (image.tagName() != QLatin1String("image")) return false;
        doc.m_size = QSize(image.attribute(QStringLiteral("w")).toInt(), image.attribute(QStringLiteral("h")).toInt());
        if (!validSize(doc.m_size)) return false;
        readOraStack(image.firstChildElement(QStringLiteral("stack")), -1, {}, 0);
        return true;
    }

    void readSvgStack(const QDomElement& container, int parent, const QVector<int>& path)
    {
        if (path.size() > 32) {
            note(message("Some groups were too deeply nested to import."));
            return;
        }
        const auto elements = children(container);
        for (int i = elements.size() - 1; i >= 0;) {
            if (doc.m_layers.size() >= kMaxLayers) {
                note(message("The image has too many layers to import."));
                return;
            }
            const auto& el = elements.at(i);
            if (!svgArtwork(el)) { --i; continue; }
            ImageLayer layer;
            layer.bounds = QRect(QPoint(), doc.m_size);
            layer.parent = parent;
            LayeredImageDocument::Data::LayerSource source;
            source.svgPath = path;
            if (!svgLayer(el)) {
                source.last = i;
                while (i > 0 && !svgLayer(elements.at(i - 1))) --i;
                source.first = i--;
                layer.name = message("Artwork");
                add(std::move(layer), std::move(source));
                continue;
            }
            source.svgPath.append(i--);
            layer.name = el.attributeNS(QLatin1String(kInkscape), QStringLiteral("label"),
                                        el.attribute(QStringLiteral("id"), message("Layer")));
            layer.opacity = opacity(svgProperty(el, QStringLiteral("opacity")));
            layer.visible = svgProperty(el, QStringLiteral("display")) != QLatin1String("none")
                         && svgProperty(el, QStringLiteral("visibility")) != QLatin1String("hidden");
            const auto nested = children(el);
            layer.group = std::any_of(nested.cbegin(), nested.cend(), svgLayer);
            const QString blend = svgProperty(el, QStringLiteral("mix-blend-mode"));
            if (layer.group) {
                if ((!blend.isEmpty() && blend != QLatin1String("normal")) || layer.opacity != 1.0)
                    note(message("Group opacity and isolated group blending may render differently."));
                const auto nestedPath = source.svgPath;
                const int index = add(std::move(layer), std::move(source));
                readSvgStack(el, index, nestedPath);
            } else {
                add(std::move(layer), std::move(source), blend);
            }
        }
    }

    bool readSvg()
    {
        QFile file(data->file);
        if (!file.open(QIODevice::ReadOnly) || file.size() > kXmlLimit) return false;
        data->svg = file.readAll();
        QDomDocument xml;
        if (!xml.setContent(data->svg, true)) return false;
        const auto root = xml.documentElement();
        QSvgRenderer renderer(data->svg);
        doc.m_size = renderer.defaultSize();
        if (!renderer.isValid() || !validSize(doc.m_size)) return false;
        const auto elements = children(root);
        if (std::any_of(elements.cbegin(), elements.cend(), svgLayer)) readSvgStack(root, -1, {});
        return true;
    }

    std::shared_ptr<const LayeredImageDocument> read(const QString& file)
    {
        data->file = file;
        const bool ok = QFileInfo(file).suffix().compare(QLatin1String("ora"), Qt::CaseInsensitive) == 0
                            ? readOra() : readSvg();
        if (!ok) return {};
        doc.m_data = data;
        return std::make_shared<LayeredImageDocument>(std::move(doc));
    }
};

bool isLayeredImageFile(const QString& path)
{
    const QString ext = QFileInfo(path).suffix().toLower();
    return ext == QLatin1String("ora") || ext == QLatin1String("svg");
}

bool isImageLayerPath(const QString& path)
{
    return layerIndex(path) >= 0 && isLayeredImageFile(imageLayerSource(path));
}

QString imageLayerSource(const QString& path)
{
    if (layerIndex(path) < 0) return path;
    const auto at = path.lastIndexOf(QLatin1String(kImageLayerMarker));
    const QString source = path.left(at);
    return isLayeredImageFile(source) ? source : path;
}

QString imageLayerPath(const QString& source, int index)
{
    return source + QLatin1String(kImageLayerMarker) + QString::number(index);
}

std::shared_ptr<const LayeredImageDocument> openLayeredImage(const QString& path)
{
    const QFileInfo file(imageLayerSource(path));
    if (!file.isFile()) return {};
    struct Entry {
        QString path;
        QDateTime modified;
        qint64 size;
        std::shared_ptr<const LayeredImageDocument> doc;
    };
    static QMutex mutex;
    static QList<Entry> cache;
    const QString key = file.absoluteFilePath();
    QMutexLocker lock(&mutex);
    for (int i = 0; i < cache.size(); ++i) {
        const auto& entry = cache.at(i);
        if (entry.path != key) continue;
        if (entry.modified == file.lastModified() && entry.size == file.size()) {
            cache.move(i, 0);
            return cache.first().doc;
        }
        cache.removeAt(i);
        break;
    }
    auto doc = LayeredImageReader().read(key);
    cache.prepend({key, file.lastModified(), file.size(), doc});
    if (cache.size() > 4) cache.removeLast();
    return doc;
}

const ImageLayer* imageLayerForPath(const LayeredImageDocument& document, const QString& path)
{
    const int index = layerIndex(path);
    if (index < 0 || index >= document.layers().size() || document.layers().at(index).group) return nullptr;
    return &document.layers().at(index);
}

QImage LayeredImageDocument::layerImage(int index) const
{
    if (index < 0 || index >= m_layers.size() || m_layers.at(index).group) return {};
    const auto& source = m_data->sources.at(index);
    if (!source.member.isEmpty()) {
        const auto bytes = zipMember(m_data->file, m_data->zip, source.member, kEntryLimit);
        return QImage::fromData(bytes, "PNG");
    }
    QDomDocument xml;
    if (!xml.setContent(m_data->svg, true)) return {};
    auto container = xml.documentElement();
    for (const int selected : source.svgPath) {
        const auto elements = children(container);
        for (int i = 0; i < elements.size(); ++i)
            if (i != selected && svgArtwork(elements.at(i))) container.removeChild(elements.at(i));
        container = elements.at(selected);
        clearLayerAppearance(container);
    }
    if (source.first >= 0) {
        const auto elements = children(container);
        for (int i = 0; i < elements.size(); ++i)
            if ((i < source.first || i > source.last) && svgArtwork(elements.at(i)))
                container.removeChild(elements.at(i));
    }
    return renderSvg(xml.toByteArray(-1), m_size);
}

QImage LayeredImageDocument::compositeImage() const
{
    if (!m_data->svg.isEmpty()) return renderSvg(m_data->svg, m_size);
    QByteArray bytes = zipMember(m_data->file, m_data->zip, QStringLiteral("mergedimage.png"), kEntryLimit);
    QBuffer buffer(&bytes);
    QImageReader reader(&buffer, "png");
    if (reader.size() == m_size) {
        const QImage merged = reader.read();
        if (!merged.isNull()) return merged;
    }
    QImage image(m_size, QImage::Format_ARGB32_Premultiplied);
    if (image.isNull()) return {};
    image.fill(Qt::transparent);
    QPainter painter(&image);
    for (int i = m_layers.size() - 1; i >= 0; --i) {
        const auto& layer = m_layers.at(i);
        if (layer.group || !layer.visible) continue;
        double alpha = layer.opacity;
        for (int p = layer.parent; p >= 0; p = m_layers.at(p).parent)
            alpha *= m_layers.at(p).visible ? m_layers.at(p).opacity : 0.;
        if (alpha <= 0.) continue;
        painter.setCompositionMode(m_data->sources.at(i).mode);
        painter.setOpacity(alpha);
        painter.drawImage(layer.bounds.topLeft(), layerImage(i));
    }
    return image;
}

QImage readLayeredStill(const QString& path)
{
    const auto doc = openLayeredImage(path);
    if (!doc) return {};
    return isImageLayerPath(path) ? doc->layerImage(layerIndex(path)) : doc->compositeImage();
}

} // namespace openvegas::media
