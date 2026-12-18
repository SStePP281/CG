#include "CascadeShadow.h"
#include "ThrowIfFaild.h"
#include "MathHelper.h"
#include "D3DUtil.h"
#include <d3dx12.h>
#include <algorithm>
#include "PathManager.h"

CascadeShadow::CascadeShadow(ShadowConfig& config, GraphicsDevice& device, World& world, AssetManager& assets, CascadeDrawFn draw) : _world(world), _assets(assets), _draw(std::move(draw)),
    _textureSize(config.Settings.ShadowTextureSize), _aspect((float)config.RenderResolution.Width / config.RenderResolution.Height)
{
    _table = device.Srv().Allocate(2);
    _dsv = device.Dsv().Allocate(CASCADE_COUNT);

    CreateTexture(device.Device());
    CreateViews(device.Device());
}

void CascadeShadow::OnConfigChanged(GraphicsDevice& device, const ShadowConfig& config)
{
    _aspect = (float)config.RenderResolution.Width / config.RenderResolution.Height;

    if (config.Settings.ShadowTextureSize == _textureSize) { return; }
    _textureSize = config.Settings.ShadowTextureSize;

    device.Release().Push(std::move(_resource));
    _table = device.ReallocateSrv(_table);

    CreateTexture(device.Device());
    CreateViews(device.Device());
}

void CascadeShadow::CreateTexture(ID3D12Device* device)
{
    CD3DX12_HEAP_PROPERTIES heapProp(D3D12_HEAP_TYPE_DEFAULT);
    D3D12_RESOURCE_DESC resDesc = CD3DX12_RESOURCE_DESC::Tex2D(DEPTH_RESOURCE_FORMAT, _textureSize, _textureSize, CASCADE_COUNT, 1, 1, 0, D3D12_RESOURCE_FLAG_ALLOW_DEPTH_STENCIL);

    D3D12_CLEAR_VALUE clearValue = {};
    clearValue.Format = DEPTH_DSV_FORMAT;
    clearValue.DepthStencil.Depth = 1.0f;
    clearValue.DepthStencil.Stencil = 0;

    ThrowIfFailed(device->CreateCommittedResource(&heapProp, D3D12_HEAP_FLAG_NONE, &resDesc, READ_STATE, &clearValue, IID_PPV_ARGS(&_resource)));
}

void CascadeShadow::CreateViews(ID3D12Device* device)
{
    D3D12_DEPTH_STENCIL_VIEW_DESC dsvDesc = {};
    dsvDesc.Format = DEPTH_DSV_FORMAT;
    dsvDesc.ViewDimension = D3D12_DSV_DIMENSION_TEXTURE2DARRAY;
    dsvDesc.Texture2DArray.MipSlice = 0;
    dsvDesc.Texture2DArray.ArraySize = 1;

    for (UINT i = 0; i < CASCADE_COUNT; i++)
    {
        dsvDesc.Texture2DArray.FirstArraySlice = i;
        device->CreateDepthStencilView(_resource.Get(), &dsvDesc, _dsv.Cpu(i));
    }

    D3D12_SHADER_RESOURCE_VIEW_DESC srvDesc = {};
    srvDesc.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
    srvDesc.Format = DEPTH_SRV_FORMAT;
    srvDesc.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2DARRAY;
    srvDesc.Texture2DArray.MostDetailedMip = 0;
    srvDesc.Texture2DArray.MipLevels = 1;
    srvDesc.Texture2DArray.FirstArraySlice = 0;
    srvDesc.Texture2DArray.ArraySize = CASCADE_COUNT;

    device->CreateShaderResourceView(_resource.Get(), &srvDesc, _table.Cpu(0));
    ShadowSrv::NullMask(device, _table.Cpu(1));
}

void CascadeShadow::Render(const ShadowContext& ctx)
{
    if (!ctx.Light) { return; }

    ID3D12GraphicsCommandList* cl = ctx.Device.CommandList();

    D3D12_VIEWPORT vp = { 0, 0, (FLOAT)_textureSize, (FLOAT)_textureSize, 0.0f, 1.0f };
    D3D12_RECT sc = { 0, 0, (LONG)_textureSize, (LONG)_textureSize };
    cl->RSSetViewports(1, &vp);
    cl->RSSetScissorRects(1, &sc);

    TransitToDepthWrite(cl);
    ClearViews(cl);

    const UINT stride = D3DUtil::CalcConstantBufferSize(sizeof(ShadowConstant));
    const auto base = ctx.Frame.ShadowCB->Resource()->GetGPUVirtualAddress();

    for (UINT k = 0; k < CASCADE_COUNT; k++)
    {
        auto dsv = _dsv.Cpu(k);
        cl->OMSetRenderTargets(0, nullptr, FALSE, &dsv);
        _draw(base + k * stride);
    }

    TransitToShaderRead(cl);
}

void CascadeShadow::TransitToDepthWrite(ID3D12GraphicsCommandList* cl)
{
    auto b = CD3DX12_RESOURCE_BARRIER::Transition(_resource.Get(), READ_STATE, D3D12_RESOURCE_STATE_DEPTH_WRITE);
    cl->ResourceBarrier(1, &b);
}

void CascadeShadow::TransitToShaderRead(ID3D12GraphicsCommandList* cl)
{
    auto b = CD3DX12_RESOURCE_BARRIER::Transition(_resource.Get(), D3D12_RESOURCE_STATE_DEPTH_WRITE, READ_STATE);
    cl->ResourceBarrier(1, &b);
}

void CascadeShadow::ClearViews(ID3D12GraphicsCommandList* cl)
{
    for (UINT i = 0; i < CASCADE_COUNT; i++)
    {
        cl->ClearDepthStencilView(_dsv.Cpu(i), D3D12_CLEAR_FLAG_DEPTH | D3D12_CLEAR_FLAG_STENCIL, 1.0f, 0, 0, nullptr);
    }
}

void CascadeShadow::Update(const ShadowContext& ctx)
{
    if (!ctx.Light) { return; }

    const float cascadeNears[] = { 1.0f,  50.0f,  200.0f };
    const float cascadeFars[] = { 50.0f, 200.0f, 1000.0f };

    XMMATRIX view = _world.MainCamera().View();

    XMMATRIX T(
        0.5f, 0.0f, 0.0f, 0.0f,
        0.0f, -0.5f, 0.0f, 0.0f,
        0.0f, 0.0f, 1.0f, 0.0f,
        0.5f, 0.5f, 0.0f, 1.0f);

    XMVECTOR lightDir = XMVector3Normalize(XMLoadFloat3(&ctx.Light->Direction));
    XMVECTOR up = XMVectorSet(0, 1, 0, 0);
    if (fabsf(XMVectorGetY(lightDir)) > 0.99f) { up = XMVectorSet(1, 0, 0, 0); }

    BoundingBox sceneBox = _world.Bounds();
    if (const TerrainData* terrain = _assets.GetTerrain(_world.Terrain()))
    {
        BoundingBox::CreateMerged(sceneBox, sceneBox, terrain->Bounds());
    }
    XMFLOAT3 sceneCorners[8];
    sceneBox.GetCorners(sceneCorners);

    auto* cb = ctx.Frame.ShadowCB.get();

    for (UINT cascade = 0; cascade < CASCADE_COUNT; cascade++)
    {
        const float nearZ = cascadeNears[cascade];
        const float farZ = cascadeFars[cascade];

        XMMATRIX cascadeProj = XMMatrixPerspectiveFovLH(0.25f * MathHelper::Pi, _aspect, nearZ, farZ);
        XMMATRIX invVP = XMMatrixInverse(nullptr, XMMatrixMultiply(view, cascadeProj));

        XMVECTOR corners[8];
        int idx = 0;
        for (int x = 0; x < 2; x++)
        {
            for (int y = 0; y < 2; y++)
            {
                for (int z = 0; z < 2; z++)
                {
                    XMVECTOR pt = XMVectorSet(2.0f * x - 1.0f, 2.0f * y - 1.0f, (float)z, 1.0f);
                    pt = XMVector4Transform(pt, invVP);
                    corners[idx++] = pt / XMVectorGetW(pt);
                }
            }
        }

        XMVECTOR center = XMVectorZero();
        for (int i = 0; i < 8; i++) { center += corners[i]; }
        center /= 8.0f;

        XMMATRIX lightView = XMMatrixLookAtLH(center - lightDir * farZ, center, up);

        float minX = FLT_MAX, maxX = -FLT_MAX;
        float minY = FLT_MAX, maxY = -FLT_MAX;
        float minZ = FLT_MAX, maxZ = -FLT_MAX;

        for (int i = 0; i < 8; i++)
        {
            XMVECTOR v = XMVector3TransformCoord(corners[i], lightView);
            float vx = XMVectorGetX(v), vy = XMVectorGetY(v), vz = XMVectorGetZ(v);
            minX = std::min(minX, vx); maxX = std::max(maxX, vx);
            minY = std::min(minY, vy); maxY = std::max(maxY, vy);
            minZ = std::min(minZ, vz); maxZ = std::max(maxZ, vz);
        }

        for (const XMFLOAT3& c : sceneCorners)
        {
            float vz = XMVectorGetZ(XMVector3TransformCoord(XMLoadFloat3(&c), lightView));
            minZ = std::min(minZ, vz);
            maxZ = std::max(maxZ, vz);
        }

        float worldTexelSizeX = (maxX - minX) / _textureSize;
        float worldTexelSizeY = (maxY - minY) / _textureSize;
        minX = floorf(minX / worldTexelSizeX) * worldTexelSizeX;
        maxX = floorf(maxX / worldTexelSizeX) * worldTexelSizeX;
        minY = floorf(minY / worldTexelSizeY) * worldTexelSizeY;
        maxY = floorf(maxY / worldTexelSizeY) * worldTexelSizeY;

        XMMATRIX lightProj = XMMatrixOrthographicOffCenterLH(minX, maxX, minY, maxY, minZ, maxZ);
        XMMATRIX lightViewProj = XMMatrixMultiply(lightView, lightProj);

        XMVECTOR originNDC = XMVector3TransformCoord(XMVectorZero(), lightViewProj);
        float texelSizeNDC = 2.0f / _textureSize;
        float snapX = floorf(XMVectorGetX(originNDC) / texelSizeNDC) * texelSizeNDC;
        float snapY = floorf(XMVectorGetY(originNDC) / texelSizeNDC) * texelSizeNDC;
        float dx = XMVectorGetX(originNDC) - snapX;
        float dy = XMVectorGetY(originNDC) - snapY;
        lightViewProj = XMMatrixMultiply(lightViewProj, XMMatrixTranslation(-dx, -dy, 0.0f));

        ShadowConstant sc;
        XMStoreFloat4x4(&sc.ViewProj, XMMatrixTranspose(lightViewProj));
        XMStoreFloat4x4(&sc.ShadowTransform, XMMatrixTranspose(XMMatrixMultiply(lightViewProj, T)));
        sc.Distances = { cascadeFars[0], cascadeFars[1], cascadeFars[2], 0.0f };
        Camera::ExtractFrustumPlanes(lightViewProj, sc.FrustumPlanes);
        XMStoreFloat4(&sc.ToLight, XMVectorSetW(XMVectorNegate(lightDir), 0.0f));

        cb->CopyData(cascade, sc);
    }
}