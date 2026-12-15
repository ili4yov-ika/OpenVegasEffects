#include "render/VideoEncoder.h"

#include <cmath>

namespace openvegas {
namespace render {

namespace {

const QString kSoftwareEncoder = QStringLiteral("libx264");

} // namespace

QStringList h264EncoderCandidates(bool hardware, const QString& preference, bool preferIntegrated)
{
    if (!hardware || preference == kSoftwareEncoder) return {kSoftwareEncoder};
    QStringList candidates;
    for (const auto& entry : h264HardwareEncoders) {
        const QString id = QString::fromLatin1(entry.id);
        if (preference == id) return {id, kSoftwareEncoder};
        if (preferIntegrated && id == QLatin1String("h264_qsv")) candidates.prepend(id);
        else candidates.append(id);
    }
#ifdef Q_OS_WIN
    candidates.append(QStringLiteral("h264_mf"));
#endif
    candidates.append(kSoftwareEncoder);
    return candidates;
}

QString h264EncoderName(const QString& encoder)
{
    for (const auto& entry : h264HardwareEncoders)
        if (encoder == QLatin1String(entry.id)) return QString::fromLatin1(entry.name);
    if (encoder == QLatin1String("h264_mf")) return QStringLiteral("Media Foundation");
    return QStringLiteral("CPU, libx264");
}

QString sampleAspectRatio(double pixelAspect)
{
    if (!(pixelAspect > 0.0)) return QStringLiteral("1/1");
    for (int denominator = 1; denominator <= 10000; ++denominator) {
        const long long numerator = std::llround(pixelAspect * denominator);
        if (numerator > 0 && std::abs(double(numerator) / denominator - pixelAspect) < 1e-6)
            return QStringLiteral("%1/%2").arg(numerator).arg(denominator);
    }
    return QStringLiteral("%1/10000").arg(std::llround(pixelAspect * 10000));
}

QStringList h264KeyFrameArguments(const QString& encoder, int interval)
{
    if (interval <= 0) return {};
    QStringList args;
    if (encoder == QLatin1String("h264_nvenc")) {
        // NVENC uses GOP 0 for intra-only. The P5 preset's default B frames
        // also exceed the available space in a two- or three-frame GOP.
        if (interval == 1) interval = 0;
        else if (interval < 4) args << QStringLiteral("-bf") << QStringLiteral("0");
    }
    args << QStringLiteral("-g") << QString::number(interval);
    return args;
}

QStringList h264EncoderArguments(const QString& encoder, int quality)
{
    const bool proxy = quality >= 0;
    const QString level = QString::number(proxy ? quality : 19);
    if (encoder == QLatin1String("h264_nvenc")) {
        return {QStringLiteral("-c:v"), encoder, QStringLiteral("-preset"), QStringLiteral("p5"),
                QStringLiteral("-rc"), QStringLiteral("vbr"), QStringLiteral("-cq"),
                level, QStringLiteral("-pix_fmt"), QStringLiteral("yuv420p")};
    }
    if (encoder == QLatin1String("h264_qsv")) {
        return {QStringLiteral("-c:v"), encoder, QStringLiteral("-global_quality"),
                proxy ? level : QStringLiteral("20"), QStringLiteral("-pix_fmt"), QStringLiteral("nv12")};
    }
    if (encoder == QLatin1String("h264_amf")) {
        return {QStringLiteral("-c:v"), encoder, QStringLiteral("-quality"),
                QStringLiteral("quality"), QStringLiteral("-rc"), QStringLiteral("cqp"),
                QStringLiteral("-qp_i"), level, QStringLiteral("-qp_p"),
                QString::number(proxy ? quality + 2 : 21), QStringLiteral("-pix_fmt"), QStringLiteral("yuv420p")};
    }
    if (encoder == QLatin1String("h264_mf")) {
        return {QStringLiteral("-c:v"), encoder, QStringLiteral("-rate_control"),
                QStringLiteral("quality"), QStringLiteral("-quality"), QStringLiteral("80"),
                QStringLiteral("-pix_fmt"), QStringLiteral("nv12")};
    }
    if (proxy) {
        return {QStringLiteral("-c:v"), kSoftwareEncoder, QStringLiteral("-preset"),
                QStringLiteral("veryfast"), QStringLiteral("-crf"), level,
                QStringLiteral("-pix_fmt"), QStringLiteral("yuv420p")};
    }
    return {QStringLiteral("-c:v"), kSoftwareEncoder, QStringLiteral("-pix_fmt"),
            QStringLiteral("yuv420p")};
}

QStringList h264EncoderArguments(const QString& encoder, const H264Rate& rate)
{
    static const char* const kProfiles[] = {"baseline", "main", "high"};
    const QString profile = QString::fromLatin1(kProfiles[qBound(0, rate.profile, 2)]);
    const QString bitRate = QString::number(qMax(100000, rate.bitRate));
    const QString maxBitRate = QString::number(qMax(rate.bitRate, rate.maxBitRate));
    const QString buffer = QString::number(2LL * qMax(rate.bitRate, rate.maxBitRate));
    QStringList args {QStringLiteral("-c:v"), encoder.isEmpty() ? kSoftwareEncoder : encoder};
    if (encoder == QLatin1String("h264_nvenc")) {
        args << QStringLiteral("-preset") << QStringLiteral("p5") << QStringLiteral("-profile:v") << profile
             << QStringLiteral("-rc") << (rate.constant ? QStringLiteral("cbr") : QStringLiteral("vbr"))
             << QStringLiteral("-b:v") << bitRate << QStringLiteral("-maxrate")
             << (rate.constant ? bitRate : maxBitRate) << QStringLiteral("-bufsize") << buffer
             << QStringLiteral("-pix_fmt") << QStringLiteral("yuv420p");
    } else if (encoder == QLatin1String("h264_qsv")) {
        args << QStringLiteral("-profile:v") << profile << QStringLiteral("-b:v") << bitRate
             << QStringLiteral("-maxrate") << (rate.constant ? bitRate : maxBitRate)
             << QStringLiteral("-pix_fmt") << QStringLiteral("nv12");
    } else if (encoder == QLatin1String("h264_amf")) {
        args << QStringLiteral("-profile:v") << profile << QStringLiteral("-rc")
             << (rate.constant ? QStringLiteral("cbr") : QStringLiteral("vbr_peak"))
             << QStringLiteral("-b:v") << bitRate << QStringLiteral("-maxrate")
             << (rate.constant ? bitRate : maxBitRate) << QStringLiteral("-pix_fmt")
             << QStringLiteral("yuv420p");
    } else if (encoder == QLatin1String("h264_mf")) {
        args << QStringLiteral("-rate_control") << (rate.constant ? QStringLiteral("cbr") : QStringLiteral("pc_vbr"))
             << QStringLiteral("-b:v") << bitRate << QStringLiteral("-pix_fmt") << QStringLiteral("nv12");
    } else {
        // libx264: a constant rate is held with HRD signalling; a variable
        // one aims at the bit rate under the ceiling.
        args << QStringLiteral("-profile:v") << profile << QStringLiteral("-b:v") << bitRate
             << QStringLiteral("-maxrate") << (rate.constant ? bitRate : maxBitRate)
             << QStringLiteral("-bufsize") << buffer;
        if (rate.constant) {
            args << QStringLiteral("-minrate") << bitRate << QStringLiteral("-x264-params")
                 << QStringLiteral("nal-hrd=cbr");
        }
        args << QStringLiteral("-pix_fmt") << QStringLiteral("yuv420p");
    }
    args << h264KeyFrameArguments(encoder, rate.keyFrameInterval);
    return args;
}

} // namespace render
} // namespace openvegas
