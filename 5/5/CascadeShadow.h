#ifndef CASCADE_SHADOW_HPP
#define CASCADE_SHADOW_HPP

#include <functional>
#include "ShadowTechnique.h"
#include "World.h"
#include "AssetManager.h"

using CascadeDrawFn = std::function<void(D3D12_GPU_VIRTUAL_ADDRESS cascadeCb)>;

class CascadeShadow : public ShadowTechnique
{
public:
    static constexpr UINT CASCADE_COUNT = 3;

    static constexpr DXGI_FORMAT DEPTH_RESOURCE_FORMAT = DXGI_FORMAT_R24G8_TYPELESS;
    static constexpr DXGI_FORMAT DEPTH_DSV_FORMAT = DXGI_FORMAT_D24_UNORM_S8_UINT;
    static constexpr DXGI_FORMAT DEPTH_SRV_FORMAT = DXGI_FORMAT_R24_UNORM_X8_TYPELESS;

public:
    CascadeShadow(ShadowConfig& config, GraphicsDevice& device, World& world, AssetManager& assets, CascadeDrawFn draw);

    ShadowMode GetMode() const override { return ShadowMode::CascadedShadowMap; }
    ShadowStage Stage() const override { return ShadowStage::BeforeGeometry; }

    void OnConfigChanged(GraphicsDevice& device, const ShadowConfig& config) override;
    void Update(const ShadowContext& ctx) override;
    void Render(const ShadowContext& ctx) override;

    DescriptorRange LightingTable() const override { return _table; }

    void BindMeshPass(ID3D12GraphicsCommandList* cl, D3D12_GPU_VIRTUAL_ADDRESS cascadeCb);

private:
    void BuildPipline(ID3D12Device* device);

    void CreateTexture(ID3D12Device* device);
    void CreateViews(ID3D12Device* device);

    void TransitToDepthWrite(ID3D12GraphicsCommandList* cl);
    void TransitToShaderRead(ID3D12GraphicsCommandList* cl);
    void ClearViews(ID3D12GraphicsCommandList* cl);

private:
    static constexpr D3D12_RESOURCE_STATES READ_STATE = D3D12_RESOURCE_STATE_DEPTH_READ | D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE;

    World& _world;
    AssetManager& _assets;
    CascadeDrawFn _draw;

    ComPtr<ID3D12Resource> _resource;
    DescriptorRange _table;
    DescriptorRange _dsv;

    UINT _textureSize = 0;
    float _aspect = 1.0f;

private:
    ComPtr<ID3D12RootSignature> _rootSignatureShadow = nullptr;
    ComPtr<ID3D12PipelineState> _psoShadow = nullptr;
};

#endif // !CASCADE_SHADOW_HPP