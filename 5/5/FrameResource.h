#ifndef FRAME_RESOURCE_HPP
#define FRAME_RESOURCE_HPP

#include <memory>

#include <Windows.h>
#include <wrl/client.h>

#include <d3d12.h>

#include "UploadBuffer.h"
#include "MathHelper.h"
#include "D3DUtil.h"
#include "ShaderTypes.h"
#include "TerrainData.h"
#include "TerrainRenderer.h"

using namespace DirectX;

using Microsoft::WRL::ComPtr;

struct PassConstants
{
    XMFLOAT4X4 View = MathHelper::Identity4x4();
    XMFLOAT4X4 InvView = MathHelper::Identity4x4();

    XMFLOAT4X4 Proj = MathHelper::Identity4x4();
    XMFLOAT4X4 InvProj = MathHelper::Identity4x4();

    XMFLOAT4X4 ViewProj = MathHelper::Identity4x4();
    XMFLOAT4X4 JitteredViewProj = MathHelper::Identity4x4();
    XMFLOAT4X4 InvViewProj = MathHelper::Identity4x4();
    XMFLOAT4X4 PrevViewProj = MathHelper::Identity4x4();

    XMFLOAT3 EyePosW = { 0.0f, 0.0f, 0.0f };
    float cbPerObjectPad1 = 0.0f;

    XMFLOAT2 RenderTargetSize = { 0.0f, 0.0f };
    XMFLOAT2 InvRenderTargetSize = { 0.0f, 0.0f };

    float NearZ = 0.0f;
    float FarZ = 0.0f;
    float TotalTime = 0.0f;
    float DeltaTime = 0.0f;

    int DebugUseBeckmann = 0;
    int TerrainDebug = 0;
    int ViewMode = 0;
    int Pad = 0;

    XMFLOAT4 FrustumPlanes[6];
};

struct TessellationConstant
{
    TessellationConstant()
    {
        TessellationFactor = 8.0f;
        MaxTessellationDistance = 35.0f;
        Pad[0] = 0.0f; Pad[1] = 0.0f;
    }

    float TessellationFactor = 16.0f;
    float MaxTessellationDistance = 50.0f;
    float Pad[2] = { 0.0f, 0.0f };
};

struct DisplacementConstant
{
    DisplacementConstant()
    {
        DisplacementScale = 0.05f;
        DisplacementBias = -0.025f;
        Pad[0] = 0.0f; Pad[1] = 0.0f;
    }

    float DisplacementScale = 0.05f;
    float DisplacementBias = -0.02f;
    float Pad[2] = { 0.0f, 0.0f };
};

struct InstanceData
{
    XMFLOAT4X4 World = MathHelper::Identity4x4();
    XMFLOAT4X4 PrevWorld = MathHelper::Identity4x4();
    XMFLOAT4X4 TexTransform = MathHelper::Identity4x4();
};

struct ShadowConstant
{
    XMFLOAT4X4 ViewProj = MathHelper::Identity4x4();
    XMFLOAT4X4 ShadowTransform = MathHelper::Identity4x4();
    XMFLOAT4 Distances = { 50.0f, 200.0f, 1000.0f, 0.0f };
    XMFLOAT4 FrustumPlanes[6];
    XMFLOAT4 ToLight;
};

struct TerrainConstant
{
    XMFLOAT2 TileOrigin = { 0.0f, 0.0f };
    float TileSize = 0.0f;
    float HeightScale = 0.0f;

    XMFLOAT2 WorldSize = { 0.0f, 0.0f };
    XMFLOAT2 WorldOffset = { 0.0f, 0.0f };

    float HeightOffset = 0.0f;
    float MorphStart = 0.0f;
    float MorphEnd = 1.0f;
    float TileCells = (float)TERRAIN_TILE_CELLS;

    int LodLevel = 0;
    int MaskCount = 0;
    int LayerCount = 0;
    int Pad = 0;

    XMFLOAT4 LayerTile[TERRAIN_MAX_LAYERS / 4] = {};
};

enum class RtShadowMethod : UINT { Stochastic = 0, Filtered = 1 };

struct RayTracingShadowConstant
{
    XMFLOAT3 LightVec;
    float LightSize;

    float TMin;
    UINT FrameIndex;
    UINT RaysPerPixel;
    float MaxDist;

    UINT Method;         
    float MaxFilterRadius;
    XMFLOAT2 pad;
};


struct FrameResource
{
public:

    FrameResource(ID3D12Device* device, UINT passCount, UINT materialCount, UINT lightCount, UINT shadowCascadeCount);
    FrameResource(const FrameResource& rhs) = delete;
    FrameResource& operator=(const FrameResource& rhs) = delete;
    ~FrameResource() {}

    std::unique_ptr<UploadBuffer<PassConstants>> PassCB = nullptr;
    std::unique_ptr<UploadBuffer<MaterialConstants>> MaterialCB = nullptr;
    std::unique_ptr<UploadBuffer<LightConstants>> LightSB = nullptr;
    std::unique_ptr<UploadBuffer<LightInfoConstants>> LightInfoCB = nullptr;
    std::unique_ptr<UploadBuffer<AtmosphereConstant>> AtmosphereCB = nullptr;

    std::unique_ptr<UploadBuffer<TessellationConstant>> TessellationCB = nullptr;
    std::unique_ptr<UploadBuffer<DisplacementConstant>> DisplacementCB = nullptr;

    std::unique_ptr<UploadBuffer<InstanceData>> InstanceDataSB = nullptr;

    std::unique_ptr<UploadBuffer<ShadowConstant>> ShadowCB = nullptr;
    std::unique_ptr<UploadBuffer<TerrainConstant>> TerrainCB = nullptr;

    std::unique_ptr<UploadBuffer<D3D12_RAYTRACING_INSTANCE_DESC>> TlasInstanceSB = nullptr;
    std::unique_ptr<UploadBuffer<RayTracingShadowConstant>> RtShadowCB = nullptr;
};

#endif // !FRAME_RESOURCE_HPP

