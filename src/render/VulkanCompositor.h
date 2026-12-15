#pragma once

#include "model3d/Renderer3D.h"

#include <QImage>
#include <QMatrix4x4>
#include <memory>

namespace openvegas::render {

// One premultiplied RGBA8 layer and the geometry used for depth tests.
struct SceneSource {
    const uchar* pixels = nullptr;
    const model3d::SurfaceBuffer* surface = nullptr;
    float distance = 0;
    QVector3D normal;
    float toPlane = 0;
    bool sheet = false;
};

class VulkanCompositor
{
public:
    VulkanCompositor();
    ~VulkanCompositor();

    // Leaves the background untouched if a CPU pass is required.
    bool composite(QImage& background, const SceneSource* sources, int count,
                   const QMatrix4x4& unproject, const QVector3D& eye);
private:
    struct State;
    std::unique_ptr<State> m_state;
};

} // namespace openvegas::render
