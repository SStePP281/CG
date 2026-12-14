#ifndef GEOMETRY_TECHNIQUE_HPP
#define GEOMETRY_TECHNIQUE_HPP

#include <vector>

#include "RenderSettings.h"
#include "RenderItem.h"
#include "FrameResource.h"
#include "GraphicsDevice.h"

struct GeometryFrame
{
    FrameResource& Frame;
    RenderSettings& Settings;
};

class GeometryTechnique
{
public:
    GeometryTechnique() = default;
    GeometryTechnique(const GeometryTechnique&) = delete;
    GeometryTechnique& operator=(const GeometryTechnique&) = delete;
    virtual ~GeometryTechnique() = default;

public:
    virtual GeometryMode GetMode() const = 0;

public:
    virtual void PrepareMesh(GraphicsDevice& device, MeshGeometry& geo, const MeshCpuData& cpu);

    virtual void DrawGBuffer(const GeometryFrame& gf, const std::vector<RenderItem*>& items) = 0;

    virtual void DrawShadow(const GeometryFrame& gf, const std::vector<RenderItem*>& items, D3D12_GPU_VIRTUAL_ADDRESS cascadeCb) = 0;
};

#endif // !GEOMETRY_TECHNIQUE_HPP
