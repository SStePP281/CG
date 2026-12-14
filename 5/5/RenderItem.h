#ifndef RENDER_ITEM_HPP
#define RENDER_ITEM_HPP

#include <string>
#include <vector>
#include "Mesh.h"
#include "Material.h"

struct MeshObject;

struct RenderItem
{
    MeshGeometry* Geo;
    MaterialHandle Material;

    uint32_t SubmeshIndex;

    std::vector<const MeshObject*> Scratch;

    std::string UsedPso;

    UINT IndexCount;
    UINT StartIndexLocation;
    int BaseVertexLocation;

    UINT VisibleInstanceCount = 0;
    UINT InstanceOffset = 0;

    UINT ShadowInstanceCount = 0;
    UINT ShadowInstanceOffset = 0;
};

#endif // !RENDER_ITEM_HPP