#ifndef RENDERER_HPP
#define RENDERER_HPP

#include <memory>
#include <vector>
#include <string>
#include <array>
#include <unordered_map>

#include <Windows.h>
#include <Windowsx.h>

#include <wrl/client.h>

#include <d3d12.h>
#include <d3dx12.h>
#include <dxgiformat.h>
#include <DirectXMath.h>
#include <DirectXColors.h>
#include <DDSTextureLoader.h>

#include "FrameResource.h"
#include "UploadBuffer.h"
#include "D3DUtil.h"
#include "MathHelper.h"
#include "ThrowIfFaild.h" 
#include "Mesh.h"
#include "Model.h"
#include "Material.h"
#include "Texture.h"
#include "LightObject.h"
#include "ShaderTypes.h"
#include "ModelParse.h"
#include "GBuffer.h"
#include "PostProcessRenderer.h"
#include "TerrainRenderer.h"
#include "AtmosphereRenderer.h"
#include "VelocityBuffers.h"
#include "AntiAliasing.h"
#include "NGXManager.h"
#include "TextureManager.h"
#include "DeferredReleaseQueue.h"
#include "FrameStats.h"
#include "Material.h"
#include "GameTimer.h"
#include "Window.h"
#include "Input.h"
#include "AssetManager.h"
#include "World.h"
#include "Octree.h"
#include "RenderView.h"
#include "ShadowTechnique.h"

class NoAA;
class TAA; 
class DLAA;

class NoShadow;
class CascadeShadow;
class RayTracingShadow;

using Microsoft::WRL::ComPtr;
using namespace DirectX;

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

class Renderer
{
public:
    Renderer(Window& window, Input& input, AssetManager& assets, World& world, GraphicsDevice& device, RenderSettings& renderSettings);
    ~Renderer();

    bool Initialize();
    void Update(const GameTimer& gt);
    void Draw(const GameTimer& gt);
    void OnDisplayResize(Resolution display);

    void ApplySettings();

public:
    const FrameStats& GetFrameStats() const { return _frameStats; }
    const FrameTimeHistory& GetFrameHistory() const { return _frameHistory; }

    FrameResource* GetFrameResources() const { return _currFrameResource; }
    GBufferTexture& GetGBufferTextures(GBufferIndex index) const { return _gBuffer->Textures[(UINT)index]; }
    DescriptorRange GetShadowSrv() const { return _currentShadow->LightingTable(); }
    DescriptorRange GetVelocitySrv() const { return _velocityBuffer->Previous().srv; }

    void SetViewFlags(const ViewFlags& flags) { _view = flags; }
    PostProcessRenderer& PostProcess() { return *_postProcess; }

    RenderSettings GetRenderSettings() const { return RenderSettings(_renderSettings); }

private:
    float AspectRatio() const { return (float)_display.Width / _display.Height; }

    void UpdateRenderResolution();
    void OnRenderResize();
    
    void SyncPostEffects();

    void AnimateMaterials(const GameTimer& gt);
    void AnimateLight(const GameTimer& gt);
    void UpdateMaterialCBs(const GameTimer& gt);
    void UpdateMainPassCB(const GameTimer& gt);
    void UpdateLightSB(const GameTimer& gt);
    void UpdateTerrainCB(const GameTimer& gt);
    void UpdateInstanceData(const GameTimer& gt);

    void BuildRootSignatureGBuffer();
    void BuildRootSignatureLightPass();
    void BuildRootSignatureTerrainPass();

    void BuildGBufferPSO();
    void BuildLightPassPSO();
    void BuildTerrainPassPSO();

    void BuildShadersAndInputLayout();

    void BuildRenderItems();
    void BuildFrameResources();

    void DrawRenderItems(ID3D12GraphicsCommandList* cmdList, const std::vector<RenderItem*>& ritems);
    void DrawTerrain(ID3D12GraphicsCommandList* cmdList);

    void DrawCascade(D3D12_GPU_VIRTUAL_ADDRESS cascadeCB);
    void DrawRenderItemsShadow(const D3D12_GPU_VIRTUAL_ADDRESS& cascadeCB);
    void DrawTerrainShadow(const D3D12_GPU_VIRTUAL_ADDRESS& cascadeCB);

private:
    std::array<const CD3DX12_STATIC_SAMPLER_DESC, 7> GetStaticSamplers();

    bool CanImplementRayTracing();

    AntiAliasing* GetAAByMode(AASettings::AAMode mode);
    ShadowTechnique* GetShadowTechniqueByMode(ShadowMode mode);

private:
    Window* _window;
    Input& _input;
    AssetManager* _assets;
    World* _world;
    GraphicsDevice* _device;

    FrameStats _frameStats;
    FrameTimeHistory _frameHistory;

    RenderSettings& _renderSettings;
    RenderSettings _applied;

    Resolution _render;
    Resolution _display;

    D3D12_VIEWPORT _screenViewport;
    D3D12_RECT _scissorRect;

    D3D12_VIEWPORT _renderViewport;
    D3D12_RECT _renderScissor;

    std::unordered_map<ModelHandle, std::vector<RenderItem*>> _modelBatches;
    uint64_t _builtWorldVersion = UINT64_MAX;
    uint64_t _builtRayTracingWorldVersion = UINT64_MAX;
    std::vector<MeshHandle> _visibleObjects;
    BoundingFrustum _camFrustum;

private:
    std::vector<std::unique_ptr<FrameResource>> _frameResources;
    FrameResource* _currFrameResource = nullptr;

    ComPtr<ID3D12RootSignature> _rootSignatureGBuffer = nullptr;
    ComPtr<ID3D12RootSignature> _rootSignatureLightPass = nullptr;
    ComPtr<ID3D12RootSignature> _rootSignatureTerrainPass = nullptr;

    std::vector<std::unique_ptr<RenderItem>> _allRitems;
    std::vector<RenderItem*> _opaqueRitems;
    std::vector<RenderItem*> _shadowRitems;

    std::unordered_map<std::string, ComPtr<ID3DBlob>> _shaders;
    std::unordered_map<std::string, ComPtr<ID3D12PipelineState>> _psos;

    std::vector<D3D12_INPUT_ELEMENT_DESC> _inputLayout;

    PassConstants _mainPassCB;

    std::unique_ptr<GBuffer> _gBuffer;
    std::unique_ptr<AtmosphereRenderer> _atmosphere;
    std::unique_ptr<TerrainRenderer> _terrain;
    std::unique_ptr<VelocityBuffers> _velocityBuffer;
    std::unique_ptr<PostProcessRenderer> _postProcess;
    std::unique_ptr<NGXManager> _ngxManager;
    
    UINT _terrainShadowCBOffset = 0;

    AntiAliasing* _currentAA = nullptr;
    std::unique_ptr<NoAA> _noAA;
    std::unique_ptr<TAA> _TAA;
    std::unique_ptr<DLAA> _DLAA;

    ShadowTechnique* _currentShadow = nullptr;
    std::unique_ptr<NoShadow> _noShadow;
    std::unique_ptr<CascadeShadow> _cascadeShadow;
    std::unique_ptr<RayTracingShadow> _rtShadow;

private:
    ViewFlags _view;

private:
    ShadowContext MakeShadowContext()
    {
        UINT unusedIndex = 0;
        return ShadowContext{ *_device, *_currFrameResource, _renderSettings.Shadow, FindShadowLight(unusedIndex) };
    }

private:
    template<class F> void ForEachLight(F&& f) const
    {
        for (const LightObject& l : _world->Lights()) { f(l); }
        if (const LightObject* sun = _atmosphere->Sun()) { f(*sun); }
    }

    const LightObject* FindShadowLight(UINT& index) const
    {
        const LightObject* found = nullptr;
        UINT i = 0;

        ForEachLight([&](const LightObject& l)
            {
                if (!l.Active) { return; }
                if (l.Type == LightType::Directional) { found = &l; index = i; }
                ++i;
            });

        return found;
    }
};

#endif // !RENDERER_HPP
