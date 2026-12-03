#include "World.h"

#include <algorithm>

using namespace DirectX;

World::World(const AssetManager& assets) : _assets(assets) {}

MeshHandle World::Spawn(ModelHandle model, const Transform& t)
{
    auto obj = std::make_unique<MeshObject>();
    obj->Model = model;
    obj->T = t;

    if (const Model* m = _assets.GetModel(model); m && m->Mesh && !m->Mesh->Submeshes.empty())
    {
        obj->LocalBounds = m->Mesh->Submeshes[0].Bounds;
        for (const Submesh& s : m->Mesh->Submeshes)
        {
            BoundingBox::CreateMerged(obj->LocalBounds, obj->LocalBounds, s.Bounds);
        }
    }

    UpdateTransform(*obj);
    obj->PrevWorld = obj->World;

    MeshHandle id = _objects.Add(std::move(obj));

    _spatialDirty = true;
    _current++;

    return id;
}

void World::RemovePostEffect(const PostProcessEffect* effect)
{
    auto it = std::find_if(_postEffects.begin(), _postEffects.end(), [effect](const auto& e) { return e.get() == effect; });
    if (it != _postEffects.end())
    {
        _postEffects.erase(it);
        _postEffectsVersion++;
    }
}

void World::Destroy(MeshHandle id)
{
    if (_objects.Remove(id))
    {
        _spatialDirty = true;
        _current++;
    }
}

void World::Update(GameTimer& gt)
{
    _objects.ForEach([&](MeshHandle, MeshObject& obj)
        {
            obj.PrevWorld = obj.World;
        });

    if (_spatialDirty) { RebuildSpatial(); }
}

void World::QueryVisible(const BoundingFrustum& frustum, std::vector<MeshHandle>& out) const
{
    out.clear();
    if (_octree) { _octree->Query(frustum, out); }
}

void World::UpdateTransform(MeshObject& obj)
{
    XMMATRIX world = obj.T.Matrix();
    XMStoreFloat4x4(&obj.World, world);
    obj.LocalBounds.Transform(obj.WorldBounds, world);
}

void World::RebuildSpatial()
{
    bool first = true;
    _bounds = BoundingBox();

    _objects.ForEach([&](MeshHandle, MeshObject& obj)
        {
            if (first) { _bounds = obj.WorldBounds; first = false; }
            else { BoundingBox::CreateMerged(_bounds, _bounds, obj.WorldBounds); }
        });

    _octree = std::make_unique<Octree<MeshHandle>>(_bounds);
    _objects.ForEach([&](MeshHandle id, MeshObject& obj) { _octree->Insert(id, obj.WorldBounds); });

    _spatialDirty = false;
}