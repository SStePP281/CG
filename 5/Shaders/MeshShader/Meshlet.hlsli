#ifndef MESHLET_HLSLI
#define MESHLET_HLSLI

#define AS_GROUP_SIZE      32
#define MS_GROUP_SIZE      128
#define MAX_MESHLET_VERTS  64
#define MAX_MESHLET_PRIMS  124

#define MESH_FLAG_CULL_FRUSTUM 1
#define MESH_FLAG_CULL_CONE    2
#define MESH_FLAG_DEBUG_COLORS 4

struct Vertex
{
    float3 Pos;
    float3 Normal;
    float4 Tangent;
    float2 TexC;
};

struct Meshlet
{
    uint VertCount;
    uint VertOffset;
    uint PrimCount;
    uint PrimOffset;
};

struct CullData
{
    float4 BoundingSphere;
    uint NormalCone;
    float ApexOffset;
};

struct Payload
{
    uint MeshletIndices[AS_GROUP_SIZE];
    uint InstanceId;
};

cbuffer cbMesh : register(MESH_CONSTS_REG)
{
    uint gMeshletOffset;
    uint gMeshletCount;
    uint gBaseVertex;
    uint gMeshFlags;
};

StructuredBuffer<Meshlet> gMeshlets : register(t0, space2);
StructuredBuffer<uint> gUniqueVertexIB : register(t1, space2);
StructuredBuffer<uint> gPrimIB : register(t2, space2);
StructuredBuffer<CullData> gCull : register(t3, space2);
StructuredBuffer<Vertex> gVertices : register(t4, space2);

uint3 UnpackPrim(uint p)
{
    return uint3(p & 0x3FF, (p >> 10) & 0x3FF, (p >> 20) & 0x3FF);
}

float4 UnpackCone(uint packed)
{
    float4 v;
    v.x = float((packed >> 0) & 0xFF);
    v.y = float((packed >> 8) & 0xFF);
    v.z = float((packed >> 16) & 0xFF);
    v.w = float((packed >> 24) & 0xFF);
    v /= 255.0;
    v.xyz = v.xyz * 2.0 - 1.0;
    return v;
}

bool IsConeDegenerate(CullData c)
{
    return (c.NormalCone >> 24) == 0xFF;
}

bool IsMeshletVisible(CullData c, float4x4 world, float4 planes[6], uint planeCount, float3 viewPos, float3 toLight, bool directional, uint flags)
{
    float3 center = mul(float4(c.BoundingSphere.xyz, 1.0), world).xyz;
    float scale = max(length(world[0].xyz), max(length(world[1].xyz), length(world[2].xyz)));
    float radius = c.BoundingSphere.w * scale;

    if (flags & MESH_FLAG_CULL_FRUSTUM)
    {
        for (uint i = 0; i < planeCount; ++i)
        {
            if (dot(planes[i], float4(center, 1.0)) < -radius)
            {
                return false;
            }
        }
    }

    if ((flags & MESH_FLAG_CULL_CONE) && !IsConeDegenerate(c))
    {
        float4 cone = UnpackCone(c.NormalCone);
        float3 axis = normalize(mul(float4(cone.xyz, 0.0), world).xyz);
        float3 apex = center - axis * c.ApexOffset * scale;
        float3 view = directional ? toLight : normalize(viewPos - apex);

        if (dot(view, -axis) > cone.w)
        {
            return false;
        }
    }

    return true;
}

uint HashU(uint x)
{
    x ^= x >> 16;
    x *= 0x7feb352du;
    x ^= x >> 15;
    x *= 0x846ca68bu;
    x ^= x >> 16;
    return x;
}

#endif