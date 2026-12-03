#ifndef SHADOW_TECHNIQUE_HPP
#define SHADOW_TECHNIQUE_HPP

#include "RenderSettings.h"
#include "DescriptorHeapAllocator.h"
#include "GraphicsDevice.h"
#include "FrameResource.h"
#include "World.h"

using ShadowMode = ShadowSettings::ShadowMode;

struct ShadowConfig
{
    ShadowSettings Settings;
    Resolution RenderResolution;
};

struct ShadowContext
{
    GraphicsDevice& Device;
    World& World;
    AssetManager& Assets;
    FrameResource& Frame;

    const LightObject* Sun;
};

struct ShadowLightingBindings
{
    DescriptorRange ShadowMap;

    D3D12_GPU_VIRTUAL_ADDRESS Constants = 0;

    ShadowMode Mode = ShadowMode::None;
};

class ShadowTechnique
{
public:
    ShadowTechnique() = default;
    ShadowTechnique(const ShadowTechnique&) = delete;
    ShadowTechnique& operator=(const ShadowTechnique&) = delete;
    virtual ~ShadowTechnique() = default;

    virtual ShadowMode GetMode() const { return ShadowMode::None; }

    virtual void OnConfigChanged(GraphicsDevice& device, const ShadowConfig& config) = 0;

    virtual void Update(const ShadowContext& context) = 0;

    virtual void Render(const ShadowContext& context) = 0;

    virtual ShadowLightingBindings GetLightingBindings() const = 0;
};

#endif // !SHADOW_TECHNIQUE_HPP
