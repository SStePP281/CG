#define MESH_CONSTS_REG b1

#include "Meshlet.hlsli"

struct InstanceData
{
    float4x4 World;
    float4x4 PrevWorld;
    float4x4 TexTransform;
};
StructuredBuffer<InstanceData> gInstanceData : register(t0, space1);

cbuffer cbShadow : register(b0)
{
    float4x4 gLightViewProj;
    float4x4 gShadowTransform;
    float4 gDistances;
    float4 gFrustumPlanes[6];
    float4 gToLight;
};

struct ShadowVertexOut
{
    float4 PosH : SV_POSITION;
};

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
            visible = IsMeshletVisible(gCull[idx], inst.World, gFrustumPlanes, 4, float3(0, 0, 0), gToLight.xyz, true, gMeshFlags);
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
void MS(uint gtid : SV_GroupThreadID, uint gid : SV_GroupID, in payload Payload p, out vertices ShadowVertexOut verts[MAX_MESHLET_VERTS], out indices uint3 tris[MAX_MESHLET_PRIMS])
{
    Meshlet m = gMeshlets[p.MeshletIndices[gid]];
    SetMeshOutputCounts(m.VertCount, m.PrimCount);

    if (gtid < m.PrimCount)
    {
        tris[gtid] = UnpackPrim(gPrimIB[m.PrimOffset + gtid]);
    }

    if (gtid < m.VertCount)
    {
        const uint vi = gUniqueVertexIB[m.VertOffset + gtid] + gBaseVertex;
        float4 posW = mul(float4(gVertices[vi].Pos, 1.0), gInstanceData[p.InstanceId].World);
        verts[gtid].PosH = mul(posW, gLightViewProj);
    }
}