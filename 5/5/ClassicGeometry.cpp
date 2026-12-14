#include "ClassicGeometry.h"

#include "GBuffer.h"
#include "CascadeShadow.h"

#include "RenderItem.h"
#include "StaticSamplers.h"


#include "D3DUtil.h"
#include "ThrowIfFaild.h"
#include "PathManager.h" 

ClassicGeometry::ClassicGeometry(GraphicsDevice& device, AssetManager& assets, FrameStats& stats)
    : _device(device), _assets(assets), _frameStats(stats)
{
    _inputLayout =
    {
        { "POSITION", 0, DXGI_FORMAT_R32G32B32_FLOAT,    0, 0,  D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0 },
        { "NORMAL",   0, DXGI_FORMAT_R32G32B32_FLOAT,    0, 12, D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0 },
        { "TANGENT",  0, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, 24, D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0 },
        { "TEXCOORD", 0, DXGI_FORMAT_R32G32_FLOAT,       0, 40, D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0 }
    };

    BuildGBufferPipline();
    BuildShadowPipline();
}

void ClassicGeometry::DrawGBuffer(const GeometryFrame& gf, const std::vector<RenderItem*>& ritems)
{
    ID3D12GraphicsCommandList* cmdList = _device.CommandList();

    cmdList->SetPipelineState(gf.View.Mode == ViewMode::Wireframe ? _psoGBufferWire.Get() : _psoGBuffer.Get());
    cmdList->SetGraphicsRootSignature(_rootSignatureGBuffer.Get());

    auto passCB = gf.Frame.PassCB->Resource();
    auto tessCB = gf.Frame.TessellationCB->Resource();
    auto dispCB = gf.Frame.DisplacementCB->Resource();

    cmdList->SetGraphicsRootConstantBufferView(6, passCB->GetGPUVirtualAddress());  // b0
    cmdList->SetGraphicsRootConstantBufferView(8, tessCB->GetGPUVirtualAddress());  // b2
    cmdList->SetGraphicsRootConstantBufferView(9, dispCB->GetGPUVirtualAddress());  // b3

    cmdList->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_3_CONTROL_POINT_PATCHLIST);

    auto matCB = gf.Frame.MaterialCB->Resource();
    UINT matCBByteSize = D3DUtil::CalcConstantBufferSize(sizeof(MaterialConstants));

    auto instanceBuffer = gf.Frame.InstanceDataSB->Resource();
    UINT instanceByteSize = sizeof(InstanceData);

    for (RenderItem* ri : ritems)
    {
        if (!ri || ri->VisibleInstanceCount == 0) { continue; }

        const Material* mat = _assets.GetMaterial(ri->Material);
        if (!mat) { continue; }

        auto vertexBuffer = ri->Geo->VertexBufferView();
        cmdList->IASetVertexBuffers(0, 1, &vertexBuffer);

        auto indexBuffer = ri->Geo->IndexBufferView();
        cmdList->IASetIndexBuffer(&indexBuffer);

        cmdList->SetGraphicsRootDescriptorTable(0, _assets.Textures().Srv(mat->AlbedoMap, DefaultTex::Albedo));
        cmdList->SetGraphicsRootDescriptorTable(1, _assets.Textures().Srv(mat->NormalMap, DefaultTex::Normal));
        cmdList->SetGraphicsRootDescriptorTable(2, _assets.Textures().Srv(mat->MetallicMap, DefaultTex::Metallic));
        cmdList->SetGraphicsRootDescriptorTable(3, _assets.Textures().Srv(mat->RoughnessMap, DefaultTex::Roughness));
        cmdList->SetGraphicsRootDescriptorTable(4, _assets.Textures().Srv(mat->AOMap, DefaultTex::AO));
        cmdList->SetGraphicsRootDescriptorTable(5, _assets.Textures().Srv(mat->DisplacementMap, DefaultTex::Displacement));

        cmdList->SetGraphicsRootConstantBufferView(7, matCB->GetGPUVirtualAddress() + ri->Material.Index * matCBByteSize);
        cmdList->SetGraphicsRootShaderResourceView(10, instanceBuffer->GetGPUVirtualAddress() + ri->InstanceOffset * instanceByteSize);

        cmdList->DrawIndexedInstanced(ri->IndexCount, ri->VisibleInstanceCount, ri->StartIndexLocation, ri->BaseVertexLocation, 0);

        _frameStats.DrawCalls++;
        _frameStats.Triangles += ri->IndexCount / 3 * ri->VisibleInstanceCount;
    }
}

void ClassicGeometry::DrawShadow(const GeometryFrame& gf, const std::vector<RenderItem*>& ritems, D3D12_GPU_VIRTUAL_ADDRESS cascadeCb)
{
    ID3D12GraphicsCommandList* cmdList = _device.CommandList();

    cmdList->SetPipelineState(_psoShadowPass.Get());
    cmdList->SetGraphicsRootSignature(_rootSignatureShadowPass.Get());
    cmdList->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    cmdList->SetGraphicsRootConstantBufferView(1, cascadeCb);

    auto instanceBuffer = gf.Frame.InstanceDataSB->Resource();
    UINT instanceByteSize = sizeof(InstanceData);

    for (RenderItem* ri : ritems)
    {
        if (!ri || ri->ShadowInstanceCount == 0) { continue; }

        auto vertexBuffer = ri->Geo->VertexBufferView();
        cmdList->IASetVertexBuffers(0, 1, &vertexBuffer);

        auto indexBuffer = ri->Geo->IndexBufferView();
        cmdList->IASetIndexBuffer(&indexBuffer);

        cmdList->SetGraphicsRootShaderResourceView(0, instanceBuffer->GetGPUVirtualAddress() + ri->ShadowInstanceOffset * instanceByteSize);

        cmdList->DrawIndexedInstanced(ri->IndexCount, ri->ShadowInstanceCount, ri->StartIndexLocation, ri->BaseVertexLocation, 0);

        _frameStats.ShadowDraws++;
    }
}

void ClassicGeometry::BuildGBufferPipline()
{
    {
        CD3DX12_DESCRIPTOR_RANGE albedoRange;
        albedoRange.Init(D3D12_DESCRIPTOR_RANGE_TYPE_SRV, 1, 0);

        CD3DX12_DESCRIPTOR_RANGE normalRange;
        normalRange.Init(D3D12_DESCRIPTOR_RANGE_TYPE_SRV, 1, 1);

        CD3DX12_DESCRIPTOR_RANGE metallicRange;
        metallicRange.Init(D3D12_DESCRIPTOR_RANGE_TYPE_SRV, 1, 2);

        CD3DX12_DESCRIPTOR_RANGE roughnessRange;
        roughnessRange.Init(D3D12_DESCRIPTOR_RANGE_TYPE_SRV, 1, 3);

        CD3DX12_DESCRIPTOR_RANGE aoRange;
        aoRange.Init(D3D12_DESCRIPTOR_RANGE_TYPE_SRV, 1, 4);

        CD3DX12_DESCRIPTOR_RANGE dispRange;
        dispRange.Init(D3D12_DESCRIPTOR_RANGE_TYPE_SRV, 1, 5);

        CD3DX12_ROOT_PARAMETER slotRootParameter[11];
        slotRootParameter[0].InitAsDescriptorTable(1, &albedoRange, D3D12_SHADER_VISIBILITY_ALL);    // t0 albedo
        slotRootParameter[1].InitAsDescriptorTable(1, &normalRange, D3D12_SHADER_VISIBILITY_ALL);    // t1 normal
        slotRootParameter[2].InitAsDescriptorTable(1, &metallicRange, D3D12_SHADER_VISIBILITY_ALL);  // t2 metallic
        slotRootParameter[3].InitAsDescriptorTable(1, &roughnessRange, D3D12_SHADER_VISIBILITY_ALL); // t3 roughness
        slotRootParameter[4].InitAsDescriptorTable(1, &aoRange, D3D12_SHADER_VISIBILITY_ALL);        // t4 ao
        slotRootParameter[5].InitAsDescriptorTable(1, &dispRange, D3D12_SHADER_VISIBILITY_ALL);      // t5 displacement

        slotRootParameter[6].InitAsConstantBufferView(0);                                            // b0 cbPass
        slotRootParameter[7].InitAsConstantBufferView(1);                                            // b1 cbMaterial
        slotRootParameter[8].InitAsConstantBufferView(2);                                            // b2 cbTessellation
        slotRootParameter[9].InitAsConstantBufferView(3);                                            // b3 cbDisplacement

        slotRootParameter[10].InitAsShaderResourceView(3, 1, D3D12_SHADER_VISIBILITY_ALL);           // t3 space1 instances

        auto staticSamplers = GetStaticSamplers();

        CD3DX12_ROOT_SIGNATURE_DESC rootSigDesc(11, slotRootParameter, (UINT)staticSamplers.size(), staticSamplers.data(), D3D12_ROOT_SIGNATURE_FLAG_ALLOW_INPUT_ASSEMBLER_INPUT_LAYOUT);

        ComPtr<ID3DBlob> serializedRootSig = nullptr;
        ComPtr<ID3DBlob> errorBlob = nullptr;
        HRESULT hr = D3D12SerializeRootSignature(&rootSigDesc, D3D_ROOT_SIGNATURE_VERSION_1, serializedRootSig.GetAddressOf(), errorBlob.GetAddressOf());

        if (errorBlob != nullptr)
        {
            OutputDebugStringA((char*)errorBlob->GetBufferPointer());
        }

        ThrowIfFailed(hr);

        ThrowIfFailed(_device.Device()->CreateRootSignature(0, serializedRootSig->GetBufferPointer(), serializedRootSig->GetBufferSize(), IID_PPV_ARGS(&_rootSignatureGBuffer)));
    }

    {
        ComPtr<ID3DBlob> vs = D3DUtil::CompileShader(LOCAL_PATH_W + L"Shaders/GBuffer.hlsl", nullptr, "VS", "vs_5_1");
        ComPtr<ID3DBlob> ps = D3DUtil::CompileShader(LOCAL_PATH_W + L"Shaders/GBuffer.hlsl", nullptr, "PS", "ps_5_1");

        ComPtr<ID3DBlob> hs = D3DUtil::CompileShader(LOCAL_PATH_W + L"Shaders/GBufferHS.hlsl", nullptr, "HS", "hs_5_1");
        ComPtr<ID3DBlob> ds = D3DUtil::CompileShader(LOCAL_PATH_W + L"Shaders/GBufferDS.hlsl", nullptr, "DS", "ds_5_1");


        D3D12_GRAPHICS_PIPELINE_STATE_DESC psoDesc = {};
        ZeroMemory(&psoDesc, sizeof(D3D12_GRAPHICS_PIPELINE_STATE_DESC));

        psoDesc.InputLayout = { _inputLayout.data(), (UINT)_inputLayout.size() };
        psoDesc.pRootSignature = _rootSignatureGBuffer.Get();

        psoDesc.VS = { reinterpret_cast<BYTE*>(vs->GetBufferPointer()), vs->GetBufferSize() };
        psoDesc.PS = { reinterpret_cast<BYTE*>(ps->GetBufferPointer()), ps->GetBufferSize() };
        psoDesc.HS = { reinterpret_cast<BYTE*>(hs->GetBufferPointer()), hs->GetBufferSize() };
        psoDesc.DS = { reinterpret_cast<BYTE*>(ds->GetBufferPointer()), ds->GetBufferSize() };

        psoDesc.RasterizerState = CD3DX12_RASTERIZER_DESC(D3D12_DEFAULT);
        psoDesc.BlendState = CD3DX12_BLEND_DESC(D3D12_DEFAULT);
        psoDesc.DepthStencilState = CD3DX12_DEPTH_STENCIL_DESC(D3D12_DEFAULT);

        psoDesc.PrimitiveTopologyType = D3D12_PRIMITIVE_TOPOLOGY_TYPE_PATCH;

        psoDesc.SampleMask = UINT_MAX;
        psoDesc.SampleDesc.Count = 1;
        psoDesc.SampleDesc.Quality = 0;

        psoDesc.NumRenderTargets = 4;
        psoDesc.RTVFormats[0] = DXGI_FORMAT_R8G8B8A8_UNORM;       // Albedo
        psoDesc.RTVFormats[1] = DXGI_FORMAT_R32G32B32A32_FLOAT;   // Normal
        psoDesc.RTVFormats[2] = DXGI_FORMAT_R8G8B8A8_UNORM;       // MatData
        psoDesc.RTVFormats[3] = DXGI_FORMAT_R16G16_FLOAT;         // Velocity 

        psoDesc.DSVFormat = GBuffer::DEPTH_DSV_FORMAT;

        ThrowIfFailed(_device.Device()->CreateGraphicsPipelineState(&psoDesc, IID_PPV_ARGS(&_psoGBuffer)));

        psoDesc.RasterizerState.FillMode = D3D12_FILL_MODE_WIREFRAME;
        ThrowIfFailed(_device.Device()->CreateGraphicsPipelineState(&psoDesc, IID_PPV_ARGS(&_psoGBufferWire)));
    }
}

void ClassicGeometry::BuildShadowPipline()
{
    {
        CD3DX12_ROOT_PARAMETER slotRootParameter[2];
        slotRootParameter[0].InitAsShaderResourceView(0, 1);
        slotRootParameter[1].InitAsConstantBufferView(0);

        CD3DX12_ROOT_SIGNATURE_DESC rootSigDesc(2, slotRootParameter, 0, 0, D3D12_ROOT_SIGNATURE_FLAG_ALLOW_INPUT_ASSEMBLER_INPUT_LAYOUT);

        ComPtr<ID3DBlob> serializedRootSig = nullptr;
        ComPtr<ID3DBlob> errorBlob = nullptr;
        HRESULT hr = D3D12SerializeRootSignature(&rootSigDesc, D3D_ROOT_SIGNATURE_VERSION_1, serializedRootSig.GetAddressOf(), errorBlob.GetAddressOf());

        if (errorBlob != nullptr)
        {
            OutputDebugStringA((char*)errorBlob->GetBufferPointer());
        }

        ThrowIfFailed(hr);

        ThrowIfFailed(_device.Device()->CreateRootSignature(0, serializedRootSig->GetBufferPointer(), serializedRootSig->GetBufferSize(), IID_PPV_ARGS(&_rootSignatureShadowPass)));
    }

    {
        D3D12_GRAPHICS_PIPELINE_STATE_DESC psoDesc = {};
        ZeroMemory(&psoDesc, sizeof(D3D12_GRAPHICS_PIPELINE_STATE_DESC));

        psoDesc.InputLayout = { _inputLayout.data(), (UINT)_inputLayout.size() };

        psoDesc.pRootSignature = _rootSignatureShadowPass.Get();
        psoDesc.RasterizerState = CD3DX12_RASTERIZER_DESC(D3D12_DEFAULT);

        ComPtr<ID3DBlob> shader = D3DUtil::CompileShader(LOCAL_PATH_W + L"Shaders/Shadow.hlsl", nullptr, "VS", "vs_5_1");
        psoDesc.VS = { reinterpret_cast<BYTE*>(shader->GetBufferPointer()), shader->GetBufferSize() };

        psoDesc.SampleMask = UINT_MAX;
        psoDesc.PrimitiveTopologyType = D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
        psoDesc.DepthStencilState = CD3DX12_DEPTH_STENCIL_DESC(D3D12_DEFAULT);
        psoDesc.RasterizerState.DepthBias = 5000;
        psoDesc.RasterizerState.SlopeScaledDepthBias = 1.5f;
        psoDesc.RasterizerState.DepthBiasClamp = 0.0f;
        psoDesc.RasterizerState.DepthClipEnable = FALSE;

        psoDesc.NumRenderTargets = 0;
        psoDesc.SampleDesc.Count = 1;
        psoDesc.SampleDesc.Quality = 0;

        psoDesc.RTVFormats[0] = DXGI_FORMAT_UNKNOWN;
        psoDesc.DSVFormat = CascadeShadow::DEPTH_DSV_FORMAT;

        ThrowIfFailed(_device.Device()->CreateGraphicsPipelineState(&psoDesc, IID_PPV_ARGS(&_psoShadowPass)));
    }
}
