#pragma once

#include "media/DecodedFrameCache.h"
#include "media/VideoProbe.h"

#include <QCache>
#include <QThreadPool>

namespace openvegas::media {

// The GUI selects the source (original or proxy). A single worker owns the
// open players. Requests stay in MediaManager until the worker is available
// so the newest playhead position takes priority after a slow seek.
class PreviewDecoder final : public QObject
{
public:
    PreviewDecoder();
    ~PreviewDecoder() override;

    bool busy() const { return m_busy; }
    bool request(const QString& path, int sourceMs, const QSize& originalSize, bool proxy,
                 bool hardware, std::function<void(QImage)> ready);
    void discardPending() { ++m_generation; }
    void reset();

private:
    bool m_busy = false;
    quint64 m_generation = 0;
    DecodedFrameCache m_cache;
    QCache<QString, VideoDecoder> m_players{4};
    QThreadPool m_worker;
};

} // namespace openvegas::media
