#include "render/VulkanCompositor.h"

#include <QFile>
#include <QVulkanInstance>
#include <rhi/qrhi.h>
#include <rhi/qrhi_platform.h>
#include <rhi/qshader.h>

#include <cstring>

namespace openvegas::render {
namespace {

constexpr int maxLayers = 16;
// Vulkan guarantees at least 128 MiB per storage buffer. Larger scenes use
// the CPU compositor instead of allocating unbounded staging buffers.
constexpr quint64 maxInput = 128ull * 1024 * 1024;
struct LayerData {
    float plane[4];
    float distance;
    qint32 depthOffset;
    qint32 reserved[2];
};
struct SceneHeader {
    float unproject[16];
    float eye[4];
    qint32 sizeAndCount[4];
    LayerData layers[maxLayers];
};
static_assert(sizeof(LayerData) == 32 && sizeof(SceneHeader) == 608);

} // namespace

struct VulkanCompositor::State {
    QVulkanInstance instance;
    std::unique_ptr<QRhi> rhi;
    std::unique_ptr<QRhiBuffer> input, output;
    std::unique_ptr<QRhiShaderResourceBindings> bindings;
    std::unique_ptr<QRhiComputePipeline> pipeline;
    QShader shader;
    bool reported = false;

    bool initialize()
    {
        QFile file(QStringLiteral(":/openvegas/composite.comp.qsb"));
        if (!file.open(QIODevice::ReadOnly)) return false;
        shader = QShader::fromSerialized(file.readAll());
        if (!shader.isValid()) return false;
        instance.setExtensions(QRhiVulkanInitParams::preferredInstanceExtensions());
        if (!instance.create()) return false;
        QRhiVulkanInitParams params;
        params.inst = &instance;
        rhi.reset(QRhi::create(QRhi::Vulkan, &params));
        return rhi && rhi->isFeatureSupported(QRhi::Compute);
    }

    bool prepare(quint32 bytesIn, quint32 bytesOut)
    {
        if (!rhi && !initialize()) return false;
        if (pipeline && input->size() >= bytesIn && output->size() >= bytesOut) return true;
        pipeline.reset();
        bindings.reset();
        input.reset(rhi->newBuffer(QRhiBuffer::Static, QRhiBuffer::StorageBuffer, bytesIn));
        output.reset(rhi->newBuffer(QRhiBuffer::Static, QRhiBuffer::StorageBuffer, bytesOut));
        if (!input->create() || !output->create()) return false;
        bindings.reset(rhi->newShaderResourceBindings());
        using Binding = QRhiShaderResourceBinding;
        bindings->setBindings({Binding::bufferLoad(0, Binding::ComputeStage, input.get()),
                               Binding::bufferStore(1, Binding::ComputeStage, output.get())});
        if (!bindings->create()) return false;
        pipeline.reset(rhi->newComputePipeline());
        pipeline->setShaderStage({QRhiShaderStage::Compute, shader});
        pipeline->setShaderResourceBindings(bindings.get());
        return pipeline->create();
    }

    bool render(QImage& base, const SceneSource* sources, const SceneHeader& header, quint32 bytesIn)
    {
        const quint32 pixels = quint32(base.width()) * base.height();
        const quint32 bytes = pixels * 4;
        if (!prepare(bytesIn, bytes)) return false;
        QRhiCommandBuffer* cb = nullptr;
        if (rhi->beginOffscreenFrame(&cb) != QRhi::FrameOpSuccess) return false;
        auto* upload = rhi->nextResourceUpdateBatch();
        upload->uploadStaticBuffer(input.get(), 0, sizeof(header), &header);
        upload->uploadStaticBuffer(input.get(), sizeof(header), bytes, base.constBits());
        QVector<float> distances;
        const QVector3D eye(header.eye[0], header.eye[1], header.eye[2]);
        for (int i = 0; i < header.sizeAndCount[2]; ++i) {
            const auto& src = sources[i];
            upload->uploadStaticBuffer(input.get(), sizeof(header) + (i + 1) * bytes, bytes, src.pixels);
            if (!src.surface) continue;
            distances.resizeForOverwrite(pixels);
            for (quint32 at = 0; at < pixels; ++at) {
                distances[at] = src.surface->has(at) ? (src.surface->positions.at(at) - eye).length()
                                                     : src.distance;
            }
            upload->uploadStaticBuffer(input.get(), sizeof(header) + header.layers[i].depthOffset * 4,
                                       bytes, distances.constData());
        }
        cb->beginComputePass(upload);
        cb->setComputePipeline(pipeline.get());
        cb->setShaderResources();
        cb->dispatch((base.width() + 7) / 8, (base.height() + 7) / 8, 1);
        QRhiReadbackResult result;
        auto* download = rhi->nextResourceUpdateBatch();
        download->readBackBuffer(output.get(), 0, bytes, &result);
        cb->endComputePass(download);
        if (rhi->endOffscreenFrame() != QRhi::FrameOpSuccess || result.data.size() != bytes) return false;
        std::memcpy(base.bits(), result.data.constData(), bytes);
        if (!reported) {
            qInfo() << "Vulkan 3D compositor active on" << rhi->driverInfo().deviceName;
            reported = true;
        }
        return true;
    }
};

VulkanCompositor::VulkanCompositor() : m_state(std::make_unique<State>()) {}
VulkanCompositor::~VulkanCompositor() = default;

bool VulkanCompositor::composite(QImage& background, const SceneSource* sources, int count,
                                 const QMatrix4x4& unproject, const QVector3D& eye)
{
    if (!m_state || !sources || count < 2 || count > maxLayers || background.isNull()
        || background.format() != QImage::Format_RGBA8888_Premultiplied
        || background.bytesPerLine() != background.width() * 4
        || Q_BYTE_ORDER != Q_LITTLE_ENDIAN) return false;
    const quint64 pixels = quint64(background.width()) * background.height();
    quint64 words = pixels * (count + 1);
    SceneHeader header{};
    std::memcpy(header.unproject, unproject.constData(), sizeof(header.unproject));
    header.eye[0] = eye.x();
    header.eye[1] = eye.y();
    header.eye[2] = eye.z();
    header.sizeAndCount[0] = background.width();
    header.sizeAndCount[1] = background.height();
    header.sizeAndCount[2] = count;
    for (int i = 0; i < count; ++i) {
        const auto& src = sources[i];
        if (!src.pixels || (src.surface && (src.surface->size != background.size()
                                            || src.surface->positions.size() != pixels))) return false;
        auto& layer = header.layers[i];
        layer.plane[0] = src.normal.x();
        layer.plane[1] = src.normal.y();
        layer.plane[2] = src.normal.z();
        layer.plane[3] = src.toPlane;
        layer.distance = src.distance;
        layer.depthOffset = src.sheet ? -1 : -2;
        if (src.surface) {
            layer.depthOffset = qint32(words);
            words += pixels;
        }
    }
    const quint64 bytes = sizeof(header) + words * 4;
    if (bytes > maxInput) return false;
    if (m_state->render(background, sources, header, quint32(bytes))) return true;
    qWarning() << "Vulkan 3D compositor unavailable, using CPU for this renderer";
    m_state.reset();
    return false;
}

} // namespace openvegas::render
