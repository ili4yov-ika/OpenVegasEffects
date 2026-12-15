#pragma once

#include <QString>
#include <QStringList>

namespace openvegas {
namespace render {

// Stored IDs are independent of the UI language and of the GPU in use.
struct HardwareEncoder {
    const char* id;
    const char* name;
};
inline constexpr HardwareEncoder h264HardwareEncoders[] = {
    {"h264_nvenc", "NVIDIA NVENC"},
    {"h264_qsv", "Intel Quick Sync Video"},
    {"h264_amf", "AMD VCE/VCN (AMF)"}
};

// Try the actual output asynchronously: a tiny probe can succeed even when
// the driver rejects the requested resolution, profile or rate control.
QStringList h264EncoderCandidates(bool hardware, const QString& preference,
                                  bool preferIntegrated = false);
QString h264EncoderName(const QString& encoder);
QStringList h264KeyFrameArguments(const QString& encoder, int interval);

// Negative quality selects export defaults. Proxies supply their quality level.
QStringList h264EncoderArguments(const QString& encoder, int quality = -1);

// An export preset's H.264 rate: profile (0 Baseline, 1 Main, 2 High), a
// constant or a variable bit rate with its ceiling, in bits per second, and
// the key frame interval in frames (0 leaves it to the encoder).
struct H264Rate
{
    int profile = 2;
    bool constant = false;
    int bitRate = 16000000;
    int maxBitRate = 24000000;
    int keyFrameInterval = 0;
};
// The same encoder at that rate, in each encoder's own options.
QStringList h264EncoderArguments(const QString& encoder, const H264Rate& rate);

// A pixel aspect ratio as FFmpeg's setsar wants it ("10/11"): the smallest
// fraction within 1e-6 of it, denominators up to 10000.
QString sampleAspectRatio(double pixelAspect);

} // namespace render
} // namespace openvegas
