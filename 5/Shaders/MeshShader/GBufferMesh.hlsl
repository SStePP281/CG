#define MESH_CONSTS_REG b4

#include "GBufferCommon.hlsl"
#include "Common.hlsli"
#include "Meshlet.hlsli"

struct InstanceData
{
    float4x4 World;
    float4x4 PrevWorld;
    float4x4 TexTransform;
};

StructuredBuffer<InstanceData> gInstanceData : register(t0, space1);

struct MeshVertexOut
{
    float4 PosH : SV_POSITION;
    float4 CurrPosH : TEXCOORD1;
    float4 PrevPosH : TEXCOORD2;
    float3 PosW : POSITION;
    float3 NormalW : NORMAL;
    float4 TangentW : TANGENT;
    float2 TexC : TEXCOORD0;
    nointerpolation uint MeshletId : MESHLET_ID;
};

MeshVertexOut TransformVertex(Vertex v, InstanceData inst, uint meshletId)
{
    MeshVertexOut o;

    float4 posW = mul(float4(v.Pos, 1.0f), inst.World);
    float3 prevPosW = mul(float4(v.Pos, 1.0f), inst.PrevWorld).xyz;

    o.PosW = posW.xyz;
    o.NormalW = normalize(mul(v.Normal, (float3x3) inst.World));
    o.TangentW = float4(normalize(mul(v.Tangent.xyz, (float3x3) inst.World)), v.Tangent.w);

    float4 texC = mul(float4(v.TexC, 0.0f, 1.0f), inst.TexTransform);
    o.TexC = mul(texC, gMatTransform).xy;

    o.PosH = mul(posW, gJitteredViewProj);
    o.CurrPosH = mul(posW, gViewProj);
    o.PrevPosH = mul(float4(prevPosW, 1.0f), gPrevViewProj);

    o.MeshletId = meshletId;
    return o;
}

groupshared Payload s_payload;
groupshared uint s_count;

[numthreads(AS_GROUP_SIZE, 1, 1)]
void AS(uint gtid : SV_GroupThreadID, uint3 gid : SV_GroupID)
{
    if (gtid == 0)
    {
        s_count = 0;
        s_payload.InstanceId = gid.y;
    }
    GroupMemoryBarrierWithGroupSync();

    const uint local = gid.x * AS_GROUP_SIZE + gtid;
    bool visible = local < gMeshletCount;

    if (visible)
    {
        const uint idx = gMeshletOffset + local;

        if (gMeshFlags & (MESH_FLAG_CULL_FRUSTUM | MESH_FLAG_CULL_CONE))
        {
            InstanceData inst = gInstanceData[gid.y];
            visible = IsMeshletVisible(gCull[idx], inst.World, gFrustumPlanes, 6, gEyePosW, float3(0, 0, 0), false, gMeshFlags);
        }

        if (visible)
        {
            uint slot;
            InterlockedAdd(s_count, 1, slot);
            s_payload.MeshletIndices[slot] = idx;
        }
    }

    GroupMemoryBarrierWithGroupSync();
    DispatchMesh(s_count, 1, 1, s_payload);
}

[outputtopology("triangle")]
[numthreads(MS_GROUP_SIZE, 1, 1)]
void MS(uint gtid : SV_GroupThreadID, uint gid : SV_GroupID, in payload Payload p,
        out vertices MeshVertexOut verts[MAX_MESHLET_VERTS],
        out indices uint3 tris[MAX_MESHLET_PRIMS])
{
    const uint meshletIndex = p.MeshletIndices[gid];
    Meshlet m = gMeshlets[meshletIndex];

    SetMeshOutputCounts(m.VertCount, m.PrimCount);

    if (gtid < m.PrimCount)
    {
        tris[gtid] = UnpackPrim(gPrimIB[m.PrimOffset + gtid]);
    }

    if (gtid < m.VertCount)
    {
        const uint vi = gUniqueVertexIB[m.VertOffset + gtid] + gBaseVertex;
        verts[gtid] = TransformVertex(gVertices[vi], gInstanceData[p.InstanceId], meshletIndex);
    }
}

struct DebugGBufferOut
{
    float4 Albedo : SV_Target0;
    float4 Normal : SV_Target1;
    float4 MatData : SV_Target2;
    float2 Velocity : SV_Target3;
};

DebugGBufferOut PSDebug(MeshVertexOut pin)
{
    const uint h = HashU(pin.MeshletId);
    const float3 color = float3(h & 255, (h >> 8) & 255, (h >> 16) & 255) / 255.0f;

    float2 curr = pin.CurrPosH.xy / pin.CurrPosH.w;
    float2 prev = pin.PrevPosH.xy / pin.PrevPosH.w;

    DebugGBufferOut o;
    o.Albedo = float4(color, 1.0f);
    o.Normal = float4(normalize(pin.NormalW), 1.0f);
    o.MatData = float4(0.0f, 1.0f, 1.0f, 1.0f);
    o.Velocity = (prev - curr) * float2(0.5f, -0.5f);
    return o;
}