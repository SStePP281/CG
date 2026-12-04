#ifndef SHADOW_TECHNIQUE_HPP
#define SHADOW_TECHNIQUE_HPP

#include "RenderSettings.h"
#include "DescriptorHeapAllocator.h"
#include "GraphicsDevice.h"
#include "FrameResource.h"
#include "World.h"

using ShadowMode = ShadowSettings::ShadowMode;

enum class ShadowStage { BeforeGeometry, AfterGeometry };

struct ShadowConfig
{
    ShadowSettings Settings;
    Resolution RenderResolution;
};

struct ShadowContext
{
    GraphicsDevice& Device;
    FrameResource& Frame;
    const ShadowSettings& Settings;
    const LightObject* Light;
};

class ShadowTechnique
{
public:
    ShadowTechnique() = default;
    ShadowTechnique(const ShadowTechnique&) = delete;
    ShadowTechnique& operator=(const ShadowTechnique&) = delete;
    virtual ~ShadowTechnique() = default;

    virtual ShadowMode GetMode() const = 0;
    virtual ShadowStage Stage() const = 0;

    virtual void OnConfigChanged(GraphicsDevice&, const ShadowConfig&) {}
    virtual void Update(const ShadowContext&) {}
    virtual void Render(const ShadowContext&) {}

    virtual DescriptorRange LightingTable() const = 0;
};

namespace ShadowSrv
{
    inline void NullCascade(ID3D12Device* d, D3D12_CPU_DESCRIPTOR_HANDLE h)
    {
        D3D12_SHADER_RESOURCE_VIEW_DESC v = {};
        v.Format = DXGI_FORMAT_R32_FLOAT;
        v.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2DARRAY;
        v.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
        v.Texture2DArray.MipLevels = 1;
        v.Texture2DArray.ArraySize = 1;
        d->CreateShaderResourceView(nullptr, &v, h);
    }

    inline void NullMask(ID3D12Device* d, D3D12_CPU_DESCRIPTOR_HANDLE h)
    {
        D3D12_SHADER_RESOURCE_VIEW_DESC v = {};
        v.Format = DXGI_FORMAT_R16G16_FLOAT;
        v.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
        v.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
        v.Texture2D.MipLevels = 1;
        d->CreateShaderResourceView(nullptr, &v, h);
    }
}

#endif // !SHADOW_TECHNIQUE_HPP
