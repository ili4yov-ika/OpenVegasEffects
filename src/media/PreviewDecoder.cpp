#include "media/PreviewDecoder.h"

namespace openvegas::media {

PreviewDecoder::PreviewDecoder()
{
    m_worker.setMaxThreadCount(1);
    m_worker.setExpiryTimeout(-1);
}

PreviewDecoder::~PreviewDecoder()
{
    m_worker.waitForDone();
}

void PreviewDecoder::reset()
{
    discardPending();
    m_worker.start([this] { m_players.clear(); });
}

bool PreviewDecoder::request(const QString& path, int sourceMs, const QSize& originalSize, bool proxy,
                             bool hardware, std::function<void(QImage)> ready)
{
    if (m_busy) return false;
    m_busy = true;
    m_worker.start([this, path, sourceMs, originalSize, proxy, hardware,
                    generation = m_generation, ready = std::move(ready)] {
        const QString key = DecodedFrameCache::keyFor(path, sourceMs, originalSize);
        const QImage frame = m_cache.fetch(key, [&] {
            const QString playerKey = hardware ? path : path + QStringLiteral("|software");
            auto* player = m_players.object(playerKey);
            if (!player) {
                player = new VideoDecoder(path, 4000, hardware);
                m_players.insert(playerKey, player);
            }
            QImage decoded = player->frameAt(sourceMs / 1000.0);
            if (proxy && !decoded.isNull() && !originalSize.isEmpty() && decoded.size() != originalSize)
                decoded = decoded.scaled(originalSize, Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
            return decoded;
        });
        QMetaObject::invokeMethod(this, [this, generation, ready, frame] {
            m_busy = false;
            if (generation == m_generation) ready(frame);
        }, Qt::QueuedConnection);
    });
    return true;
}

} // namespace openvegas::media
