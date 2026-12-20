#include "media/MediaManager.h"

#include <QDir>
#include <QCoreApplication>
#include <QFileInfo>
#include <QMutexLocker>
#include <QStringList>

#include "core/Log.h"
#include "media/PsdDocument.h"
#include "media/LayeredImage.h"
#include "media/VideoProbe.h"
#include "media/VlcBackend.h"
#include "model3d/ModelLoader.h"

namespace openvegas {
namespace media {

MediaAsset* MediaManager::assetByIdForEdit(const core::Identifier& id)
{
    for (auto& asset : m_assets) if (asset.id() == id) return &asset;
    return nullptr;
}

MediaManager::MediaManager()
{
    m_supportedExtensions = videoFileExtensions() + imageFileExtensions() + audioFileExtensions()
                            + model3d::modelExtensions();
}

MediaAsset MediaManager::assetById(const core::Identifier& id) const
{
    for (const MediaAsset& asset : m_assets) {
        if (asset.id() == id) {
            return asset;
        }
    }
    return MediaAsset{};
}

MediaAsset MediaManager::assetByFilePath(const QString& filePath) const
{
    const QString norm = QDir::cleanPath(filePath);
    for (const MediaAsset& asset : m_assets) {
        if (QDir::cleanPath(asset.filePath()) == norm) {
            return asset;
        }
    }
    return MediaAsset{};
}

MediaAsset* MediaManager::assetByFilePathForEdit(const QString& filePath)
{
    const QString norm = QDir::cleanPath(filePath);
    for (MediaAsset& asset : m_assets) {
        if (QDir::cleanPath(asset.filePath()) == norm) {
            return &asset;
        }
    }
    return nullptr;
}

MediaKind MediaManager::kindForPath(const QString& filePath)
{
    const QString suffix = QFileInfo(filePath).suffix().toLower();
    if (videoFileExtensions().contains(suffix)) {
        return MediaKind::Video;
    }
    if (imageFileExtensions().contains(suffix)) {
        return MediaKind::Image;
    }
    if (audioFileExtensions().contains(suffix)) {
        return MediaKind::Audio;
    }
    return MediaKind::Video;
}

void MediaManager::registerMissingFile(const QString& filePath)
{
    if (!filePath.isEmpty() && !assetByFilePath(filePath).isValid()) {
        if (filePath.endsWith(QLatin1String(kModelAnimationMarker))) {
            m_assets.push_back(MediaAsset::fromModelAnimation(
                filePath.chopped(int(qstrlen(kModelAnimationMarker))), 0.0, 0.0));
            return;
        }
        MediaAsset asset;
        asset.setFilePath(filePath);
        m_assets.push_back(asset);
    }
}

core::Result MediaManager::importModelAnimation(const QString& filePath, QString* assetPath)
{
    const QString file = filePath.endsWith(QLatin1String(kModelAnimationMarker))
        ? filePath.chopped(int(qstrlen(kModelAnimationMarker))) : filePath;
    const QFileInfo info(file);
    if (!info.exists()) {
        return core::Result::fail(core::ResultStatus::MissingResource,
                                  QStringLiteral("File not found: %1").arg(file));
    }
    const QString marked = info.absoluteFilePath() + QLatin1String(kModelAnimationMarker);
    if (assetPath) *assetPath = marked;
    for (const MediaAsset& existing : m_assets) {
        if (existing.filePath() == marked) return core::Result::ok();
    }
    const auto source = model3d::animationSource(info.absoluteFilePath());
    if (!source || source->animations.isEmpty()) {
        return core::Result::fail(core::ResultStatus::InvalidArgument,
                                  QCoreApplication::translate("AnimationSettingsDialog",
                                                              "The animation could not be imported."));
    }
    const model3d::ModelAnimation& first = source->animations.first();
    m_assets.push_back(MediaAsset::fromModelAnimation(info.absoluteFilePath(), first.duration, first.frameRate));
    return core::Result::ok();
}

core::Result MediaManager::importFile(const QString& filePath)
{
    // A model animation asset's path (dragged from Media, or stored).
    if (filePath.endsWith(QLatin1String(kModelAnimationMarker))) return importModelAnimation(filePath);
    // An image-sequence asset path (dragged from Media, or stored in a
    // project): the asset itself, or the run around its first still.
    if (filePath.endsWith(QLatin1String(kImageSequenceMarker))) {
        for (const MediaAsset& existing : m_assets) {
            if (existing.filePath() == filePath) return core::Result::ok();
        }
        const QString first = filePath.chopped(int(qstrlen(kImageSequenceMarker)));
        return importImageSequence(findImageSequence(first), 30.0);
    }
    // A virtual layer selected during import or loaded from a project.
    if (isPsdMarkerPath(filePath) || isImageLayerPath(filePath)) {
        const QString source = isImageLayerPath(filePath) ? imageLayerSource(filePath) : psdFileOfPath(filePath);
        const QFileInfo document(source);
        if (!document.exists()) {
            return core::Result::fail(core::ResultStatus::MissingResource,
                                      QStringLiteral("File not found: %1").arg(document.filePath()));
        }
        const QString path = document.absoluteFilePath() + filePath.mid(source.size());
        for (const MediaAsset& existing : m_assets) {
            if (existing.filePath() == path) return core::Result::ok();
        }
        if (!stillImageSize(path).isValid()) {
            return core::Result::fail(core::ResultStatus::InvalidArgument,
                                      QStringLiteral("The layer is not in %1").arg(document.fileName()));
        }
        MediaAsset asset;
        asset.setFilePath(path);
        m_assets.push_back(asset);
        return core::Result::ok();
    }
    const QFileInfo info(filePath);
    if (!info.exists()) {
        return core::Result::fail(core::ResultStatus::MissingResource,
                                  QStringLiteral("File not found: %1").arg(filePath));
    }

    MediaAsset asset;
    asset.setFilePath(info.absoluteFilePath());
    if (isLayeredImageFile(filePath) && !openLayeredImage(info.absoluteFilePath()))
        return core::Result::fail(core::ResultStatus::InvalidArgument,
                                  QStringLiteral("Could not read the image: %1").arg(info.fileName()));

    // Video carries its length and resolution inside the file. Without reading
    // them the timeline fell back to a fixed three seconds for every clip, so
    // an imported video was cut short or padded regardless of what it is.
    if (asset.kind() == MediaKind::Video || asset.kind() == MediaKind::Audio) {
        const VideoInfo probed = probeVideo(asset.filePath(), 4000, asset.kind() == MediaKind::Video);
        asset.setFileStreams(probed.streams);
        // An extension the lists do not know: a file with sound and no
        // picture is audio, not a video without frames.
        if (asset.kind() == MediaKind::Video && probed.valid && !probed.streams.hasVideo
            && !probed.streams.audio.isEmpty()) {
            asset.setAudioOnly();
        }
        if (probed.valid) {
            asset.setDurationSeconds(probed.durationSeconds);
            if (probed.frameSize.isValid() && !probed.frameSize.isEmpty()) {
                asset.setFrameSize(probed.frameSize);
            }
            asset.setFilePixelAspect(probed.pixelAspect);
            asset.setFileFrameRate(probed.frameRate);
        } else {
            OV_LOG_WARN(QStringLiteral("Could not read video properties: %1").arg(asset.filePath()));
        }
    }

    for (const MediaAsset& existing : m_assets) {
        if (existing.filePath() == asset.filePath()) {
            return core::Result::ok();
        }
    }

    m_assets.push_back(asset);
    return core::Result::ok();
}


core::Result MediaManager::importModel(const QString& filePath, const model3d::ImportSettings& settings)
{
    const QFileInfo info(filePath);
    if (!info.exists()) {
        return core::Result::fail(core::ResultStatus::MissingResource,
                                  QStringLiteral("File not found: %1").arg(filePath));
    }

    const model3d::LoadResult loaded = model3d::loadModel(info.absoluteFilePath(), settings);
    if (!loaded.ok) {
        // The reference reports a failed model import as "The 3D model could
        // not be imported." and says no more; the loader's own reason is more
        // use than that, so it is passed through.
        return core::Result::fail(core::ResultStatus::InvalidArgument, loaded.message);
    }
    if (!loaded.message.isEmpty()) {
        OV_LOG_WARN(QStringLiteral("%1: %2").arg(info.fileName(), loaded.message));
    }

    MediaAsset asset;
    asset.setFilePath(info.absoluteFilePath());

    {
        QMutexLocker lock(&m_videoMutex);
        model3d::Mesh mesh = loaded.mesh;
        m_modelSourceMaterials.insert(asset.id().value(), mesh.materials);
        model3d::applyMaterialSettings(mesh, m_modelMaterials.value(asset.id().value()));
        m_models.insert(asset.id().value(), mesh);
        ++m_modelRevisions[asset.id().value()];
        m_modelSettings.insert(asset.id().value(), settings);
    }

    // A re-import of the same file replaces the geometry above and keeps the
    // single asset, which is what makes the settings dialog's Update Preview
    // land on the layers already using it.
    for (const MediaAsset& existing : m_assets) {
        if (existing.filePath() == asset.filePath()) {
            return core::Result::ok();
        }
    }
    m_assets.push_back(asset);
    return core::Result::ok();
}

model3d::Mesh MediaManager::modelMesh(const core::Identifier& id) const
{
    QMutexLocker lock(&m_videoMutex);
    return m_models.value(id.value());
}

quint64 MediaManager::modelRevision(const core::Identifier& id) const
{
    QMutexLocker lock(&m_videoMutex);
    return m_modelRevisions.value(id.value());
}

bool MediaManager::hasModel(const core::Identifier& id) const
{
    QMutexLocker lock(&m_videoMutex);
    return m_models.contains(id.value());
}

model3d::ImportSettings MediaManager::modelSettings(const core::Identifier& id) const
{
    QMutexLocker lock(&m_videoMutex);
    return m_modelSettings.value(id.value());
}

void MediaManager::setModelMaterials(const core::Identifier& id, const QVector<model3d::Material>& materials)
{
    QMutexLocker lock(&m_videoMutex);
    if (materials.isEmpty()) m_modelMaterials.remove(id.value());
    else m_modelMaterials.insert(id.value(), materials);
    if (!m_modelSourceMaterials.contains(id.value())) return;
    model3d::Mesh mesh = m_models.value(id.value());
    mesh.materials = m_modelSourceMaterials.value(id.value());
    model3d::applyMaterialSettings(mesh, materials);
    m_models.insert(id.value(), mesh);
    ++m_modelRevisions[id.value()];
}

QVector<model3d::Material> MediaManager::modelMaterialEdits(const core::Identifier& id) const
{
    QMutexLocker lock(&m_videoMutex);
    return m_modelMaterials.value(id.value());
}

core::Result MediaManager::importImageSequence(const QStringList& files, double frameRate,
                                               QString* assetPath)
{
    if (files.size() < 2 || !QFileInfo::exists(files.first())) {
        return core::Result::fail(core::ResultStatus::MissingResource,
                                  QStringLiteral("Image sequence not found: %1")
                                      .arg(files.value(0)));
    }
    const MediaAsset asset = MediaAsset::fromImageSequence(files, frameRate);
    if (assetPath) *assetPath = asset.filePath();
    for (const MediaAsset& existing : m_assets) {
        if (existing.filePath() == asset.filePath()) {
            return core::Result::ok();
        }
    }
    m_assets.push_back(asset);
    return core::Result::ok();
}

core::Result MediaManager::importFiles(const QStringList& paths)
{
    for (const QString& path : paths) {
        const core::Result r = importFile(path);
        if (r.isFailure()) {
            return r;
        }
    }
    return core::Result::ok();
}

void MediaManager::removeAsset(const core::Identifier& id)
{
    for (int i = m_assets.size() - 1; i >= 0; --i) {
        if (m_assets[i].id() == id) {
            m_assets.removeAt(i);
            return;
        }
    }
}

void MediaManager::clear()
{
    m_assets.clear();
    {
        QMutexLocker lock(&m_videoMutex);
        m_models.clear();
        m_modelSettings.clear();
        m_modelMaterials.clear();
        m_modelSourceMaterials.clear();
    }
    // The frame cache and the pending requests are keyed by asset id, so they
    // would otherwise outlive the assets they belong to.
    clearVideoFrames();
}

void MediaManager::replaceProjectAssets(MediaManager&& staged)
{
    if (&staged == this) return;
    QMutexLocker lock(&m_videoMutex);
    m_assets = std::move(staged.m_assets);
    m_models = std::move(staged.m_models);
    m_modelSettings = std::move(staged.m_modelSettings);
    m_modelMaterials = std::move(staged.m_modelMaterials);
    m_modelSourceMaterials = std::move(staged.m_modelSourceMaterials);
    m_videoFrames.clear(); m_videoFrameOrder.clear(); m_videoFrameBytes = 0;
    m_lastVideoFrames.clear(); m_videoRequests.clear();
}

QString MediaManager::adoptAsset(const MediaManager& other, const core::Identifier& id)
{
    const MediaAsset asset = other.assetById(id);
    if (!asset.isValid()) return QString();
    if (assetByFilePath(asset.filePath()).isValid()) return asset.filePath();
    m_assets.push_back(asset);
    if (other.m_models.contains(id.value())) {
        m_models.insert(id.value(), other.m_models.value(id.value()));
        ++m_modelRevisions[id.value()];
        m_modelSettings.insert(id.value(), other.m_modelSettings.value(id.value()));
        if (other.m_modelMaterials.contains(id.value()))
            m_modelMaterials.insert(id.value(), other.m_modelMaterials.value(id.value()));
        if (other.m_modelSourceMaterials.contains(id.value()))
            m_modelSourceMaterials.insert(id.value(), other.m_modelSourceMaterials.value(id.value()));
    }
    return asset.filePath();
}

// Frames are keyed by asset and position in the source, so a scrub back and forth
// reuses what has already been decoded.
QString MediaManager::frameKey(const core::Identifier& id, int sourceMilliseconds)
{
    return id.value() + QLatin1Char(0x23) + QString::number(sourceMilliseconds);
}

QImage MediaManager::videoFrame(const core::Identifier& id, int sourceMilliseconds) const
{
    const QString key = frameKey(id, sourceMilliseconds);
    QMutexLocker lock(&m_videoMutex);
    const auto it = m_videoFrames.constFind(key);
    if (it != m_videoFrames.constEnd()) {
        return it.value();
    }
    // Miss: leave a request for the GUI thread rather than decoding here.
    const QPair<core::Identifier, int> request(id, sourceMilliseconds);
    if (!m_videoRequests.contains(request)) {
        m_videoRequests.append(request);
    }
    // Dragging the playhead asks for frames far faster than they can be
    // decoded, so the queue is capped and the oldest entries - the positions
    // the playhead has already left - are the ones dropped.
    const int kMaxPendingRequests = 24;
    while (m_videoRequests.size() > kMaxPendingRequests) {
        m_videoRequests.removeFirst();
    }
    return QImage();
}

void MediaManager::putVideoFrame(const core::Identifier& id, int sourceMilliseconds,
                                 const QImage& frame)
{
    // A null frame is still recorded: it marks the decode as attempted so
    // an unreadable file is not requested again on every render.
    const QString key = frameKey(id, sourceMilliseconds);
    QMutexLocker lock(&m_videoMutex);
    // Another render may have asked again while this decode was in flight.
    m_videoRequests.removeOne(qMakePair(id, sourceMilliseconds));
    const auto existing = m_videoFrames.constFind(key);
    if (existing == m_videoFrames.constEnd()) {
        m_videoFrameOrder.append(key);
    } else {
        m_videoFrameBytes -= existing.value().sizeInBytes();
    }
    m_videoFrames.insert(key, frame);
    m_videoFrameBytes += frame.sizeInBytes();
    if (!frame.isNull()) {
        m_lastVideoFrames.insert(id.value(), frame);
    }

    // Bounded by bytes, not by a frame count: at four bytes a pixel a 4K frame
    // is 34 MB against a 1080p frame's 8, so a fixed count that is comfortable
    // for one is several gigabytes for the other. The oldest go first.
    const qint64 kMaxCacheBytes = 256LL * 1024 * 1024;
    while (m_videoFrameBytes > kMaxCacheBytes && m_videoFrameOrder.size() > 1) {
        const QString oldest = m_videoFrameOrder.takeFirst();
        m_videoFrameBytes -= m_videoFrames.take(oldest).sizeInBytes();
    }
}

QImage MediaManager::lastVideoFrame(const core::Identifier& id) const
{
    QMutexLocker lock(&m_videoMutex);
    return m_lastVideoFrames.value(id.value());
}

bool MediaManager::takeVideoRequest(core::Identifier* id, int* sourceMilliseconds)
{
    QMutexLocker lock(&m_videoMutex);
    if (m_videoRequests.isEmpty()) {
        return false;
    }
    // Newest first: the last request is the one the current playhead needs,
    // and anything older is a position that has already been scrubbed past.
    const QPair<core::Identifier, int> request = m_videoRequests.takeLast();
    if (id) {
        *id = request.first;
    }
    if (sourceMilliseconds) {
        *sourceMilliseconds = request.second;
    }
    return true;
}

void MediaManager::clearVideoFrames()
{
    QMutexLocker lock(&m_videoMutex);
    m_videoFrames.clear();
    m_videoFrameOrder.clear();
    m_videoFrameBytes = 0;
    m_lastVideoFrames.clear();
    m_videoRequests.clear();
}

} // namespace media
} // namespace openvegas
