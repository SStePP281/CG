#ifndef CLASSIC_GEOMETRY_HPP
#define CLASSIC_GEOMETRY_HPP

#include "GeometryTechnique.h"
#include "FrameStats.h"
#include "AssetManager.h"

class ClassicGeometry : public GeometryTechnique
{
public:
    ClassicGeometry(GraphicsDevice& device, AssetManager& assets, FrameStats& stats);

    GeometryMode GetMode() const override { return GeometryMode::Classic; }

    void DrawGBuffer(const GeometryFrame& gf, const std::vector<RenderItem*>& items) override;
    void DrawShadow(const GeometryFrame& gf, const std::vector<RenderItem*>& items, D3D12_GPU_VIRTUAL_ADDRESS cascadeCb) override;

private:
    void BuildGBufferPipline();
    void BuildShadowPipline();

private:
    GraphicsDevice& _device;
    AssetManager& _assets;
    FrameStats& _frameStats;

    ComPtr<ID3D12RootSignature> _rootSignatureGBuffer;
    ComPtr<ID3D12PipelineState> _psoGBuffer;
    ComPtr<ID3D12PipelineState> _psoGBufferWire;

    ComPtr<ID3D12RootSignature> _rootSignatureShadowPass;
    ComPtr<ID3D12PipelineState> _psoShadowPass;

    std::vector<D3D12_INPUT_ELEMENT_DESC> _inputLayout;
};
#endif // !CLASSIC_GEOMETRY_HPP
