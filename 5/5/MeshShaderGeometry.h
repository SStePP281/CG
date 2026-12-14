#ifndef MESH_SHADER_GEOMETRY_HPP
#define MESH_SHADER_GEOMETRY_HPP

#include "GeometryTechnique.h"
#include "AssetManager.h"
#include "FrameStats.h"

class MeshShaderGeometry : public GeometryTechnique
{
public:
    MeshShaderGeometry(GraphicsDevice& device, AssetManager& assets, FrameStats& stats, const GeometrySettings& settings);

    GeometryMode GetMode() const override { return GeometryMode::MeshShader; }
    void DrawGBuffer(const GeometryFrame& gf, const std::vector<RenderItem*>& items) override;
    void DrawShadow(const GeometryFrame& gf, const std::vector<RenderItem*>& items, D3D12_GPU_VIRTUAL_ADDRESS cascadeCb) override;

private:
    struct MeshConsts { UINT MeshletOffset, MeshletCount, BaseVertex, Flags; };

    enum GBufferRoot : UINT { GB_Albedo, GB_Normal, GB_Metallic, GB_Roughness, GB_AO, GB_Pass, GB_Material, GB_Instances, GB_MeshData, GB_Consts, GB_Count };
    enum ShadowRoot : UINT { SH_Instances, SH_Cascade, SH_MeshData, SH_Consts, SH_Count };

    void BuildGBufferPipline();
    void BuildShadowPipline();

    UINT CullFlags(bool allowDebug) const;
    static constexpr UINT GroupsX(UINT meshlets) { return (meshlets + 31) / 32; }

    ComPtr<ID3D12PipelineState> CreateMeshPso(ID3D12RootSignature* rootSig, IDxcBlob* as, IDxcBlob* ms, IDxcBlob* ps, const D3D12_RASTERIZER_DESC& rasterizer, 
                                              UINT rtCount, const DXGI_FORMAT* rtFormats, DXGI_FORMAT dsvFormat);

private:
    GraphicsDevice& _device;
    AssetManager& _assets;
    FrameStats& _frameStats;
    const GeometrySettings& _settings;

    ComPtr<ID3D12RootSignature> _rootSignatureGBuffer, _rootSignatureShadow;
    ComPtr<ID3D12PipelineState> _psoGBuffer, _psoGBufferWire, _psoGBufferDebug, _psoShadow;
};
#endif // !MESH_SHADER_GEOMETRY_HPP
