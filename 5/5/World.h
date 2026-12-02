#ifndef WORLD_HPP
#define WORLD_HPP

#include <memory>
#include <vector>

#include "Transform.h"
#include "MeshObject.h"
#include "LightObject.h"
#include "GameTimer.h"
#include "Camera.h"
#include "AtmosphereData.h"
#include "Octree.h"
#include "SlotPool.h"
#include "AssetManager.h"
#include "PostProcessEffect.h"
#include <optional>

class World
{
public:
    explicit World(const AssetManager& assets);

    MeshHandle Spawn(ModelHandle model, const Transform& t = Transform());
    void Destroy(MeshHandle id);

    MeshObject* Get(MeshHandle id) { return _objects.Get(id); }
    const MeshObject* Get(MeshHandle id) const { return _objects.Get(id); }
    size_t ObjectCount() const { return _objects.Count(); }

    void SetTerrain(TerrainHandle h) { _terrain = h; _current++; }
    TerrainHandle Terrain() const { return _terrain; }

    void SetAtmosphere(AtmosphereHandle h) { _atmosphere = h; _current++; }
    AtmosphereHandle Atmosphere() const { return _atmosphere; }

    template<class F> void ForEachObject(F&& f) { _objects.ForEach(std::forward<F>(f)); }

    std::vector<LightObject>& Lights() { return _lights; }
    const std::vector<LightObject>& Lights() const { return _lights; }

    template<class T, class... Args> T& AddPostEffect(Args&&... args)
    {
        auto effect = std::make_unique<T>(std::forward<Args>(args)...);
        T& ref = *effect;
        _postEffects.push_back(std::move(effect));
        _postEffectsVersion++;
        return ref;
    }
    void RemovePostEffect(const PostProcessEffect* effect);
    const std::vector<std::unique_ptr<PostProcessEffect>>& PostEffects() const { return _postEffects; }
    uint64_t PostEffectsVersion() const { return _postEffectsVersion; }

    Camera& MainCamera() { return _camera; }
    const Camera& MainCamera() const { return _camera; }

    void Update(GameTimer& gt);

    void QueryVisible(const DirectX::BoundingFrustum& frustum, std::vector<MeshHandle>& out) const;
    const DirectX::BoundingBox& Bounds() const { return _bounds; }
    uint64_t Version() const { return _current; }

private:
    void UpdateTransform(MeshObject& obj);
    void RebuildSpatial();

    const AssetManager& _assets;

    SlotPool<MeshObject> _objects;
    std::vector<LightObject> _lights;
    Camera _camera;

    TerrainHandle _terrain;
    AtmosphereHandle _atmosphere;

    std::vector<std::unique_ptr<PostProcessEffect>> _postEffects;
    uint64_t _postEffectsVersion = 0;

    std::unique_ptr<Octree<MeshHandle>> _octree;
    DirectX::BoundingBox _bounds;
    bool _spatialDirty = true;
    uint64_t _current = 0;
};

#endif // !WORLD_HPP