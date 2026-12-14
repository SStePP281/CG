#include "MeshShaderGeometry.h"

#include "StaticSamplers.h"
#include "RenderItem.h"
#include "GBuffer.h"
#include "CascadeShadow.h"

#include "D3DUtil.h"
#include "ThrowIfFaild.h"
#include "PathManager.h"

namespace
{
    struct MeshPsoStream
    {
        CD3DX12_PIPELINE_STATE_STREAM_ROOT_SIGNATURE        RootSig;
        CD3DX12_PIPELINE_STATE_STREAM_AS                    AS;
        CD3DX12_PIPELINE_STATE_STREAM_MS                    MS;
        CD3DX12_PIPELINE_STATE_STREAM_PS                    PS;
        CD3DX12_PIPELINE_STATE_STREAM_BLEND_DESC            Blend;
        CD3DX12_PIPELINE_STATE_STREAM_SAMPLE_MASK           SampleMask;
        CD3DX12_PIPELINE_STATE_STREAM_RASTERIZER            Rasterizer;
        CD3DX12_PIPELINE_STATE_STREAM_DEPTH_STENCIL         DepthStencil;
        CD3DX12_PIPELINE_STATE_STREAM_RENDER_TARGET_FORMATS RtFormats;
        CD3DX12_PIPELINE_STATE_STREAM_DEPTH_STENCIL_FORMAT  DsvFormat;
        CD3DX12_PIPELINE_STATE_STREAM_SAMPLE_DESC           Sample;
    };

    D3D12_SHADER_BYTECODE Bytecode(IDxcBlob* b)
    {
        return b ? D3D12_SHADER_BYTECODE{ b->GetBufferPointer(), b->GetBufferSize() } : D3D12_SHADER_BYTECODE{};
    }
}

MeshShaderGeometry::MeshShaderGeometry(GraphicsDevice& device, AssetManager& assets, FrameStats& stats, const GeometrySettings& settings)
    : _device(device), _assets(assets), _frameStats(stats), _settings(settings)
{
    BuildGBufferPipline();
    BuildShadowPipline();
}

void MeshShaderGeometry::BuildGBufferPipline()
{
    {
        CD3DX12_DESCRIPTOR_RANGE tex[5];
        for (UINT i = 0; i < 5; ++i) { tex[i].Init(D3D12_DESCRIPTOR_RANGE_TYPE_SRV, 1, i); }          // t0..t4 (PS)

        CD3DX12_DESCRIPTOR_RANGE meshData;
        meshData.Init(D3D12_DESCRIPTOR_RANGE_TYPE_SRV, 5, 0, 2);                                      // t0..t4, space2

        {
            CD3DX12_ROOT_PARAMETER p[GB_Count];
            for (UINT i = 0; i < 5; ++i) { p[i].InitAsDescriptorTable(1, &tex[i], D3D12_SHADER_VISIBILITY_PIXEL); }
            p[GB_Pass].InitAsConstantBufferView(0);                                         // b0 cbPass
            p[GB_Material].InitAsConstantBufferView(1);                                     // b1 cbMaterial
            p[GB_Instances].InitAsShaderResourceView(0, 1);                                 // t0 space1
            p[GB_MeshData].InitAsDescriptorTable(1, &meshData);                             // space2
            p[GB_Consts].InitAsConstants(4, 4);                                             // b2

            auto samplers = GetStaticSamplers();
            CD3DX12_ROOT_SIGNATURE_DESC desc(GB_Count, p, (UINT)samplers.size(), samplers.data(), D3D12_ROOT_SIGNATURE_FLAG_NONE);

            ComPtr<ID3DBlob> blob, err;
            HRESULT hr = D3D12SerializeRootSignature(&desc, D3D_ROOT_SIGNATURE_VERSION_1, &blob, &err);
            if (err) { OutputDebugStringA((char*)err->GetBufferPointer()); }
            ThrowIfFailed(hr);
            ThrowIfFailed(_device.Device()->CreateRootSignature(0, blob->GetBufferPointer(), blob->GetBufferSize(), IID_PPV_ARGS(&_rootSignatureGBuffer)));
        }
    }

    {
        const std::wstring dir = LOCAL_PATH_W + L"Shaders/";
        const std::wstring mesh = dir + L"MeshShader/";

        ComPtr<IDxcBlob> _gbufferAS = D3DUtil::CompileDxc(mesh + L"GBufferMesh.hlsl", L"AS", L"as_6_5", dir);
        ComPtr<IDxcBlob> _gbufferMS = D3DUtil::CompileDxc(mesh + L"GBufferMesh.hlsl", L"MS", L"ms_6_5", dir);
        ComPtr<IDxcBlob> _gbufferPS = D3DUtil::CompileDxc(dir + L"GBuffer.hlsl", L"PS", L"ps_6_5", dir);
        ComPtr<IDxcBlob> _gbufferPSDebug = D3DUtil::CompileDxc(mesh + L"GBufferMesh.hlsl", L"PSDebug", L"ps_6_5", dir);

        const DXGI_FORMAT gbufferFormats[4] =
        {
            DXGI_FORMAT_R8G8B8A8_UNORM,        // Albedo
            DXGI_FORMAT_R32G32B32A32_FLOAT,    // Normal
            DXGI_FORMAT_R8G8B8A8_UNORM,        // MatData
            DXGI_FORMAT_R16G16_FLOAT           // Velocity
        };

        D3D12_RASTERIZER_DESC solid = CD3DX12_RASTERIZER_DESC(D3D12_DEFAULT);
        D3D12_RASTERIZER_DESC wire = solid;
        wire.FillMode = D3D12_FILL_MODE_WIREFRAME;

        _psoGBuffer = CreateMeshPso(_rootSignatureGBuffer.Get(), _gbufferAS.Get(), _gbufferMS.Get(), _gbufferPS.Get(), solid, 4, gbufferFormats, GBuffer::DEPTH_DSV_FORMAT);
        _psoGBufferWire = CreateMeshPso(_rootSignatureGBuffer.Get(), _gbufferAS.Get(), _gbufferMS.Get(), _gbufferPS.Get(), wire, 4, gbufferFormats, GBuffer::DEPTH_DSV_FORMAT);
        _psoGBufferDebug = CreateMeshPso(_rootSignatureGBuffer.Get(), _gbufferAS.Get(), _gbufferMS.Get(), _gbufferPSDebug.Get(), solid, 4, gbufferFormats, GBuffer::DEPTH_DSV_FORMAT);
    }
}

void MeshShaderGeometry::BuildShadowPipline()
{
    {
        CD3DX12_DESCRIPTOR_RANGE tex[5];
        for (UINT i = 0; i < 5; ++i) { tex[i].Init(D3D12_DESCRIPTOR_RANGE_TYPE_SRV, 1, i); }          // t0..t4 (PS)

        CD3DX12_DESCRIPTOR_RANGE meshData;
        meshData.Init(D3D12_DESCRIPTOR_RANGE_TYPE_SRV, 5, 0, 2);                                      // t0..t4, space2

        CD3DX12_ROOT_PARAMETER p[SH_Count];
        p[SH_Instances].InitAsShaderResourceView(0, 1);               // t0 space1
        p[SH_Cascade].InitAsConstantBufferView(0);                    // b0 cbShadow
        p[SH_MeshData].InitAsDescriptorTable(1, &meshData);
        p[SH_Consts].InitAsConstants(4, 1);                           // b1

        CD3DX12_ROOT_SIGNATURE_DESC desc(SH_Count, p, 0, nullptr, D3D12_ROOT_SIGNATURE_FLAG_NONE);

        ComPtr<ID3DBlob> blob, err;
        HRESULT hr = D3D12SerializeRootSignature(&desc, D3D_ROOT_SIGNATURE_VERSION_1, &blob, &err);
        if (err) { OutputDebugStringA((char*)err->GetBufferPointer()); }
        ThrowIfFailed(hr);
        ThrowIfFailed(_device.Device()->CreateRootSignature(0, blob->GetBufferPointer(), blob->GetBufferSize(), IID_PPV_ARGS(&_rootSignatureShadow)));
    }

    {
        const std::wstring dir = LOCAL_PATH_W + L"Shaders/";
        const std::wstring mesh = dir + L"MeshShader/";

        ComPtr<IDxcBlob> _shadowAS = D3DUtil::CompileDxc(mesh + L"ShadowMesh.hlsl", L"AS", L"as_6_5", dir);
        ComPtr<IDxcBlob> _shadowMS = D3DUtil::CompileDxc(mesh + L"ShadowMesh.hlsl", L"MS", L"ms_6_5", dir);

        D3D12_RASTERIZER_DESC shadowRast = CD3DX12_RASTERIZER_DESC(D3D12_DEFAULT);
        shadowRast.DepthBias = 5000;
        shadowRast.SlopeScaledDepthBias = 1.5f;
        shadowRast.DepthBiasClamp = 0.0f;
        shadowRast.DepthClipEnable = FALSE;

        _psoShadow = CreateMeshPso(_rootSignatureShadow.Get(), _shadowAS.Get(), _shadowMS.Get(), nullptr, shadowRast, 0, nullptr, CascadeShadow::DEPTH_DSV_FORMAT);
    }
}

ComPtr<ID3D12PipelineState> MeshShaderGeometry::CreateMeshPso(ID3D12RootSignature* rootSig, IDxcBlob* as, IDxcBlob* ms, IDxcBlob* ps, const D3D12_RASTERIZER_DESC& rasterizer, UINT rtCount, const DXGI_FORMAT* rtFormats, DXGI_FORMAT dsvFormat)
{
    D3D12_RT_FORMAT_ARRAY rt = {};
    rt.NumRenderTargets = rtCount;
    for (UINT i = 0; i < rtCount; ++i) { rt.RTFormats[i] = rtFormats[i]; }

    MeshPsoStream s;
    s.RootSig = rootSig;
    s.AS = Bytecode(as);
    s.MS = Bytecode(ms);
    s.PS = Bytecode(ps);
    s.Blend = CD3DX12_BLEND_DESC(D3D12_DEFAULT);
    s.SampleMask = UINT_MAX;
    s.Rasterizer = CD3DX12_RASTERIZER_DESC(rasterizer);
    s.DepthStencil = CD3DX12_DEPTH_STENCIL_DESC(D3D12_DEFAULT);
    s.RtFormats = rt;
    s.DsvFormat = dsvFormat;
    s.Sample = DXGI_SAMPLE_DESC{ 1, 0 };

    D3D12_PIPELINE_STATE_STREAM_DESC desc = { sizeof(s), &s };

    ComPtr<ID3D12PipelineState> pso;
    auto device2 = _device.Device<ID3D12Device2>();
    ThrowIfFailed(device2->CreatePipelineState(&desc, IID_PPV_ARGS(&pso)));
    return pso;
}

UINT MeshShaderGeometry::CullFlags(bool allowDebug) const
{
    UINT f = 0;
    if (_settings.MeshletFrustumCulling) { f |= 1; }
    if (_settings.MeshletConeCulling) { f |= 2; }
    if (allowDebug && _settings.DebugMeshletColors) { f |= 4; }
    return f;
}

void MeshShaderGeometry::DrawGBuffer(const GeometryFrame& gf, const std::vector<RenderItem*>& items)
{
    auto cl = _device.CommandList<ID3D12GraphicsCommandList6>();

    ID3D12PipelineState* pso = _settings.DebugMeshletColors ? _psoGBufferDebug.Get() : (gf.View.Mode == ViewMode::Wireframe ? _psoGBufferWire.Get() : _psoGBuffer.Get());
    cl->SetPipelineState(pso);
    cl->SetGraphicsRootSignature(_rootSignatureGBuffer.Get());
    cl->SetGraphicsRootConstantBufferView(GB_Pass, gf.Frame.PassCB->Resource()->GetGPUVirtualAddress());

    auto matCB = gf.Frame.MaterialCB->Resource();
    const UINT matCBByteSize = D3DUtil::CalcConstantBufferSize(sizeof(MaterialConstants));

    auto instanceBuffer = gf.Frame.InstanceDataSB->Resource();
    const UINT instanceByteSize = sizeof(InstanceData);
    const UINT flags = CullFlags(true);

    for (RenderItem* ri : items)
    {
        if (!ri || ri->VisibleInstanceCount == 0) { continue; }

        const MeshGeometry* geo = ri->Geo;
        if (!geo->Meshlets.Valid()) { continue; }

        const Submesh& sm = geo->Submeshes[ri->SubmeshIndex];
        if (sm.MeshletCount == 0) { continue; }

        const Material* mat = _assets.GetMaterial(ri->Material);
        if (!mat) { continue; }

        cl->SetGraphicsRootDescriptorTable(GB_Albedo, _assets.Textures().Srv(mat->AlbedoMap, DefaultTex::Albedo));
        cl->SetGraphicsRootDescriptorTable(GB_Normal, _assets.Textures().Srv(mat->NormalMap, DefaultTex::Normal));
        cl->SetGraphicsRootDescriptorTable(GB_Metallic, _assets.Textures().Srv(mat->MetallicMap, DefaultTex::Metallic));
        cl->SetGraphicsRootDescriptorTable(GB_Roughness, _assets.Textures().Srv(mat->RoughnessMap, DefaultTex::Roughness));
        cl->SetGraphicsRootDescriptorTable(GB_AO, _assets.Textures().Srv(mat->AOMap, DefaultTex::AO));

        cl->SetGraphicsRootConstantBufferView(GB_Material, matCB->GetGPUVirtualAddress() + ri->Material.Index * matCBByteSize);
        cl->SetGraphicsRootShaderResourceView(GB_Instances, instanceBuffer->GetGPUVirtualAddress() + ri->InstanceOffset * instanceByteSize);
        cl->SetGraphicsRootDescriptorTable(GB_MeshData, geo->Meshlets.Srv.Gpu());

        const MeshConsts c = { sm.MeshletOffset, sm.MeshletCount, (UINT)sm.BaseVertexLocation, flags };
        cl->SetGraphicsRoot32BitConstants(GB_Consts, 4, &c, 0);

        cl->DispatchMesh(GroupsX(sm.MeshletCount), ri->VisibleInstanceCount, 1);   // Y = номер инстанса

        _frameStats.DrawCalls++;
        _frameStats.Triangles += ri->IndexCount / 3 * ri->VisibleInstanceCount;
    }
}

void MeshShaderGeometry::DrawShadow(const GeometryFrame& gf, const std::vector<RenderItem*>& items, D3D12_GPU_VIRTUAL_ADDRESS cascadeCb)
{
    auto cl = _device.CommandList<ID3D12GraphicsCommandList6>();

    cl->SetPipelineState(_psoShadow.Get());
    cl->SetGraphicsRootSignature(_rootSignatureShadow.Get());
    cl->SetGraphicsRootConstantBufferView(SH_Cascade, cascadeCb);

    auto instanceBuffer = gf.Frame.InstanceDataSB->Resource();
    const UINT instanceByteSize = sizeof(InstanceData);
    const UINT flags = CullFlags(false);

    for (RenderItem* ri : items)
    {
        if (!ri || ri->ShadowInstanceCount == 0) { continue; }

        const MeshGeometry* geo = ri->Geo;
        if (!geo->Meshlets.Valid()) { continue; }

        const Submesh& sm = geo->Submeshes[ri->SubmeshIndex];
        if (sm.MeshletCount == 0) { continue; }

        cl->SetGraphicsRootShaderResourceView(SH_Instances, instanceBuffer->GetGPUVirtualAddress() + ri->ShadowInstanceOffset * instanceByteSize);
        cl->SetGraphicsRootDescriptorTable(SH_MeshData, geo->Meshlets.Srv.Gpu());

        const MeshConsts c = { sm.MeshletOffset, sm.MeshletCount, (UINT)sm.BaseVertexLocation, flags };
        cl->SetGraphicsRoot32BitConstants(SH_Consts, 4, &c, 0);

        cl->DispatchMesh(GroupsX(sm.MeshletCount), ri->ShadowInstanceCount, 1);

        _frameStats.ShadowDraws++;
    }
}