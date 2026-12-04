#define NOMINMAX

#include "Renderer.h"

#include <cmath>
#include <iostream>
#include <fstream> 
#include <d3dcompiler.h>
#include <array>
#include <algorithm>
#include <random>
#include <map>

#include <ResourceUploadBatch.h>

#include "LunaDDSTextureLoader.h"
#include "D3DUtil.h"
#include "ThrowIfFaild.h"
#include "WICTextureLoader.h"

#include "NoAA.h"
#include "TAA.h"
#include "DLAA.h"

#include "NoShadow.h"
#include "CascadeShadow.h"
#include "RayTracingShadow.h"

#include "PathManager.h"

using namespace DirectX;

namespace LightPassRoot
{
	enum : UINT
	{
		GBuffer,
		Lights,
		Pass,
		LightInfo,
		ShadowCB,
		Atmosphere,
		IBL,
		Velocity,
		Exposure,
		Shadow,
		Count
	};
}

Renderer::Renderer(Window& window, Input& input, AssetManager& assets, World& world, GraphicsDevice& device, RenderSettings& renderSettings) :
	_window(&window), _input(input), _assets(&assets), _world(&world), _device(&device), _renderSettings(renderSettings)
{
	UpdateRenderResolution();
}

Renderer::~Renderer() { if (_device) { _device->Flush(); } }

bool Renderer::Initialize()
{
	_device->BeginImmediate();

	_ngxManager = std::make_unique<NGXManager>(_device->Device());
	if (!_ngxManager->IsInitialized())
	{
		MessageBox(0, L"RegisterNGXManager Failed.", 0, 0);
	}

	{
		auto sampler = GetStaticSamplers();

		AAInitContext ctx = { *_device, sampler.data(), (UINT)sampler.size() };

		_noAA = std::make_unique<NoAA>();
		_TAA = std::make_unique<TAA>(ctx);
		_DLAA = std::make_unique<DLAA>(_ngxManager.get(), ctx);

		_currentAA = GetAAByMode(_renderSettings.AA.Mode);

		OnDisplayResize(_device->BackBufferSize());

		_noAA->OnResize(*_device, _renderSettings.AA, _display);
		_TAA->OnResize(*_device, _renderSettings.AA, _display);
		_DLAA->OnResize(*_device, _renderSettings.AA, _display);
	}

	_gBuffer = std::make_unique<GBuffer>(*_device, _render);

	_atmosphere = std::make_unique<AtmosphereRenderer>();
	_terrain = std::make_unique<TerrainRenderer>(*_device);

	_velocityBuffer = std::make_unique<VelocityBuffers>(*_device);
	_velocityBuffer->OnResize(*_device, _render);

	_postProcess = std::make_unique<PostProcessRenderer>(*_device, _render, _display);
	SyncPostEffects();

	{
		ShadowContext context = MakeShadowContext();

		ShadowConfig config;
		config.RenderResolution = _render;
		config.Settings = _renderSettings.Shadow;

		_renderSettings.Shadow.RtAvailable = CanImplementRayTracing();
		if (_renderSettings.Shadow.RtAvailable)
		{
			_rtShadow = std::make_unique<RayTracingShadow>(config, *_device, *_world, *_assets, *_gBuffer);
		}
		else
		{
			MessageBox(0, L"DXR not supported.", 0, 0);
			if (_renderSettings.Shadow.Mode == ShadowMode::RayTraced)
			{
				_renderSettings.Shadow.Mode = ShadowMode::CascadedShadowMap;
			}
		}

		_noShadow = std::make_unique<NoShadow>(*_device);
		_cascadeShadow = std::make_unique<CascadeShadow>(config, *_device, *_world, *_assets, [this](D3D12_GPU_VIRTUAL_ADDRESS cb) { DrawCascade(cb); });
		
		_currentShadow = GetShadowTechniqueByMode(_renderSettings.Shadow.Mode);
	}

	BuildRenderItems();
	BuildFrameResources();

	BuildRootSignatureGBuffer();
	BuildRootSignatureLightPass();
	BuildRootSignatureTerrainPass();

	BuildShadersAndInputLayout();

	BuildGBufferPSO();
	BuildLightPassPSO();
	BuildTerrainPassPSO();

	_device->EndImmediate();

	return true;
}

void Renderer::UpdateRenderResolution()
{
	_render = _currentAA ? _currentAA->ComputeRenderResolution(_renderSettings.AA, _display) : _display;
}

void Renderer::OnDisplayResize(Resolution display)
{
	_display = display;

	_screenViewport = { 0.0f, 0.0f, (float)_display.Width, (float)_display.Height, 0.0f, 1.0f };
	_scissorRect = { 0, 0, (LONG)_display.Width, (LONG)_display.Height };

	UpdateRenderResolution();
	OnRenderResize();
}

void Renderer::ApplySettings()
{
	if (_renderSettings.Shadow != _applied.Shadow)
	{
		_currentShadow = GetShadowTechniqueByMode(_renderSettings.Shadow.Mode);
		_currentShadow->OnConfigChanged(*_device, { _renderSettings.Shadow, _render });
		_applied.Shadow = _renderSettings.Shadow;
	}

	if (_renderSettings.AA != _applied.AA)
	{
		_currentAA = GetAAByMode(_renderSettings.AA.Mode);

		UpdateRenderResolution();
		OnRenderResize();

		_applied.AA = _renderSettings.AA;
	}

	const TerrainData* terrainData = _assets->GetTerrain(_world->Terrain());
	if (_terrain->NeedsRebuild(terrainData))
	{
		_terrain->SetData(terrainData);
	}

	const AtmosphereData* atmosphereData = _assets->GetAtmosphere(_world->Atmosphere());
	if (_atmosphere->NeedsRebuild(atmosphereData))
	{
		_atmosphere->SetData(atmosphereData);
	}

	SyncPostEffects();
}

void Renderer::SyncPostEffects()
{
	if (_postProcess->NeedsRebuild(_world->PostEffectsVersion()))
	{
		_postProcess->SetEffects(*_device, _world->PostEffects(), _world->PostEffectsVersion());
	}
}

void Renderer::OnRenderResize()
{
	_renderViewport = _screenViewport;
	_renderViewport.Width = (float)_render.Width;
	_renderViewport.Height = (float)_render.Height;

	_renderScissor = { 0, 0, (LONG)_render.Width, (LONG)_render.Height };

	ID3D12Device* d = _device->Device();
	ID3D12GraphicsCommandList* l = _device->CommandList();

	if (_gBuffer.get() != nullptr) { _gBuffer->OnResize(*_device, _render); }
	if (_postProcess.get() != nullptr) { _postProcess->OnResize(*_device, _render, _display); }
	if (_velocityBuffer.get() != nullptr) { _velocityBuffer->OnResize(*_device, _render); }

	if (_TAA != nullptr) { _TAA->OnResize(*_device, _renderSettings.AA, _display); }
	if (_DLAA != nullptr) { _DLAA->OnResize(*_device, _renderSettings.AA, _display); }
	if (_currentAA != nullptr) {  _currentAA->ResetHistory(); }

	if (_cascadeShadow != nullptr) { _cascadeShadow->OnConfigChanged(*_device, { _renderSettings.Shadow, _render }); }
	if (_rtShadow != nullptr) { _rtShadow->OnConfigChanged(*_device, { _renderSettings.Shadow, _render }); }
	if (_currentShadow != nullptr) { _currentShadow->OnConfigChanged(*_device, { _renderSettings.Shadow, _render }); }
}

void Renderer::Update(const GameTimer& gt)
{
	_currFrameResource = _frameResources[_device->FrameIndex()].get();

	_frameHistory.Push(gt.DeltaTime() * 1000.0f);

	_frameStats.ResetPerFrame();
	_frameStats.SrvUsed = _device->Srv().Used();
	_frameStats.SrvCapacity = _device->Srv().Capacity();
	_frameStats.RtvUsed = _device->Rtv().Used();
	_frameStats.RtvCapacity = _device->Rtv().Capacity();

	ApplySettings();
	_postProcess->Update(_renderSettings, gt.DeltaTime());

	AnimateMaterials(gt);
	AnimateLight(gt);

	UpdateMaterialCBs(gt);
	UpdateMainPassCB(gt);

	_atmosphere->Update(*_currFrameResource->AtmosphereCB.get());
	_currentShadow->Update(MakeShadowContext());

	UpdateLightSB(gt);
	UpdateTerrainCB(gt);

	UpdateInstanceData(gt);
}

void Renderer::Draw(const GameTimer& gt)
{
	ID3D12GraphicsCommandList* l = _device->CommandList();

	const ShadowContext shadowCtx = MakeShadowContext();
	const bool shadowBeforeGeometry = _currentShadow->Stage() == ShadowStage::BeforeGeometry;

	// SHADOW (CASCADE)
	if (shadowBeforeGeometry) { _currentShadow->Render(shadowCtx); }

	//GEOMETRY PASS (GBuffer)

	l->RSSetViewports(1, &_renderViewport);
	l->RSSetScissorRects(1, &_renderScissor);

	_gBuffer->TransitToOpaqueRenderingState(l);
	_gBuffer->ClearView(l);

	_velocityBuffer->TransitCurrentToWrite(l);
	_velocityBuffer->ClearCurrent(l);

	std::array<D3D12_CPU_DESCRIPTOR_HANDLE, 4> rtvs =
	{
       _gBuffer->Textures[(UINT)GBufferIndex::Albedo].RTV.Cpu(),
       _gBuffer->Textures[(UINT)GBufferIndex::Normal].RTV.Cpu(),
       _gBuffer->Textures[(UINT)GBufferIndex::MatData].RTV.Cpu(),
	   _velocityBuffer->CurrentRTV().Cpu()
	};

	auto dsv = _gBuffer->Textures[(UINT)GBufferIndex::Depth].DSV.Cpu();
	l->OMSetRenderTargets((UINT)rtvs.size(), rtvs.data(), FALSE, &dsv);
	
	DrawRenderItems(l, _opaqueRitems);
	DrawTerrain(l);

	_gBuffer->TransitToLightRenderingState(l);
	
	_velocityBuffer->TransitCurrentToRead(l);

	//SHADOW (RT)
	if (!shadowBeforeGeometry) { _currentShadow->Render(shadowCtx); }

	//LIGHTING PASS

	auto toRT = CD3DX12_RESOURCE_BARRIER::Transition(_postProcess->SceneColor(), D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE, D3D12_RESOURCE_STATE_RENDER_TARGET);
	l->ResourceBarrier(1, &toRT);

	float clearColor[4] = { 0, 0, 0, 1 };
	auto hdrRTV = _postProcess->SceneColorRtv().Cpu();
	l->ClearRenderTargetView(hdrRTV, clearColor, 0, nullptr);

	D3D12_CPU_DESCRIPTOR_HANDLE depth = _gBuffer->Textures[(UINT)GBufferIndex::Depth].DSV.Cpu();
	l->OMSetRenderTargets(1, &hdrRTV, FALSE, &depth);

	l->SetPipelineState(_psos["lightPass"].Get());
	l->SetGraphicsRootSignature(_rootSignatureLightPass.Get());

	auto& gb = _gBuffer->Textures;
	l->SetGraphicsRootDescriptorTable(LightPassRoot::GBuffer, gb[(UINT)GBufferIndex::Albedo].SRV.Gpu());  // t0 Albedo // t1 Normal // t2 MatData // t3 Depth

	l->SetGraphicsRootShaderResourceView(LightPassRoot::Lights, _currFrameResource->LightSB->Resource()->GetGPUVirtualAddress());	       // t4 LightSB
	l->SetGraphicsRootConstantBufferView(LightPassRoot::Pass, _currFrameResource->PassCB->Resource()->GetGPUVirtualAddress());	           // b0 PassCB
	l->SetGraphicsRootConstantBufferView(LightPassRoot::LightInfo, _currFrameResource->LightInfoCB->Resource()->GetGPUVirtualAddress());   // b1 LightInfoCB
	l->SetGraphicsRootConstantBufferView(LightPassRoot::ShadowCB, _currFrameResource->ShadowCB->Resource()->GetGPUVirtualAddress());       // b2 ShadowCB
	l->SetGraphicsRootConstantBufferView(LightPassRoot::Atmosphere, _currFrameResource->AtmosphereCB->Resource()->GetGPUVirtualAddress()); // b3 AtmosphereCB

	if (const AtmosphereData* atm = _atmosphere->Data())
	{
		l->SetGraphicsRootDescriptorTable(LightPassRoot::IBL, atm->Srv().Gpu());   // t5 irradiance, t6 specular, t7 BRDF
	}
	l->SetGraphicsRootDescriptorTable(LightPassRoot::Velocity, _velocityBuffer->Current().srv.Gpu());   // t8 Velocity
	l->SetGraphicsRootDescriptorTable(LightPassRoot::Exposure, _postProcess->ExposureSrv().Gpu());      // t9 Exposure (EV100)
	l->SetGraphicsRootDescriptorTable(LightPassRoot::Shadow,   _currentShadow->LightingTable().Gpu());  // t0_1 ShadowMap

	// Fullscreen quad
	l->IASetVertexBuffers(0, 0, nullptr);
	l->IASetIndexBuffer(nullptr);
	l->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);

	l->RSSetViewports(1, &_renderViewport);
	l->RSSetScissorRects(1, &_renderScissor);

	l->DrawInstanced(3, 1, 0, 0);

	auto toSRV = CD3DX12_RESOURCE_BARRIER::Transition(_postProcess->SceneColor(), D3D12_RESOURCE_STATE_RENDER_TARGET, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
	l->ResourceBarrier(1, &toSRV);

	// TAA PASS

	AAInputs in = {};
	in.color = { _postProcess->SceneColor(), _postProcess->SceneColorSrv() };
	in.depth = { _gBuffer->Textures[(UINT)GBufferIndex::Depth].Resource.Get(), _gBuffer->Textures[(UINT)GBufferIndex::Depth].SRV };
	in.prevVelocity = _velocityBuffer->Previous();
	in.velocity = _velocityBuffer->Current();

	_currentAA->Resolve(l, in);

	ID3D12DescriptorHeap* heapsAfterAA[] = { _device->Srv().Heap() };
	l->SetDescriptorHeaps(1, heapsAfterAA);

	//POST_PROCESS PASS

	l->RSSetViewports(1, &_screenViewport);
	l->RSSetScissorRects(1, &_scissorRect);

	_postProcess->Execute(l, _currentAA->OutputSrv(), gb[(UINT)GBufferIndex::Albedo].SRV, _device->BackBufferRtv(), _device->FrameIndex()); // G-buffer table: Albedo, Normal, MatData, Depth

	//PRESENT

	_velocityBuffer->Swap();
}

void Renderer::AnimateMaterials(const GameTimer& gt)
{
	//float t = gt.TotalTime();

	//for (auto& kv : _materials)
	//{
	//	Material* mat = kv.second.get();

	//	float pulse = 0.5f * sinf(2.0f * t) + 0.5f;
	//	mat->Data.MatTransform._11 = 0.8f + 0.2f * pulse;
	//	mat->Data.MatTransform._22 = mat->Data.MatTransform._11;

	//	mat->NumFramesDirty = NUM_FRAME_RECOURCES;
	//}
}

void Renderer::AnimateLight(const GameTimer& gt)
{
	//float angle = gt.TotalTime() * 0.314f + XM_PIDIV4;

	//for (int i = 0; i < (int)_lights.size(); i++)
	//{
	//	if (_lights[i].Data.LightType != (int)LightType::Directional) { continue; }

	//	XMVECTOR dir = XMVector3Normalize(XMVectorSet(cosf(angle), -sinf(angle), 0.0f, 0.0f));

	//	XMStoreFloat3(&_lights[i].Data.Direction, dir);
	//	_lights[i].NumFramesDirty = NUM_FRAME_RECOURCES;
	//}
}

void Renderer::UpdateMaterialCBs(const GameTimer& gt)
{
	auto currMaterialCB = _currFrameResource->MaterialCB.get();

	_assets->ForEachMaterial([&](MaterialHandle h, Material& m)
		{
			if (m.NumFramesDirty <= 0) { return; }

			MaterialConstants c;
			c.DiffuseAlbedo = m.DiffuseAlbedo;
			c.Roughness = m.Roughness;
			c.Metallic = m.Metallic;
			c.NormalIntencity = m.NormalIntensity;

			currMaterialCB->CopyData(h.Index, c);
			m.NumFramesDirty--;
		});
}

void Renderer::UpdateMainPassCB(const GameTimer& gt)
{
	Camera& cam = _world->MainCamera();

	_camFrustum = cam.Frustum(AspectRatio());

	XMMATRIX view = cam.View();
	XMMATRIX proj = cam.Proj(AspectRatio());

	XMMATRIX invView = XMMatrixInverse(nullptr, view);
	XMMATRIX invProj = XMMatrixInverse(nullptr, proj);

	XMMATRIX viewProj = XMMatrixMultiply(view, proj);

	XMMATRIX jitteredViewProj = viewProj;
	if (_currentAA->UsesJitter())
	{
		XMFLOAT2 jitter = _currentAA->NextJitterPx();
		jitteredViewProj = XMMatrixMultiply(viewProj, XMMatrixTranslation(jitter.x, jitter.y, 0.0f));
	}

	XMMATRIX invViewProj = XMMatrixInverse(nullptr, jitteredViewProj);

	XMStoreFloat4x4(&_mainPassCB.View, XMMatrixTranspose(view));
	XMStoreFloat4x4(&_mainPassCB.InvView, XMMatrixTranspose(invView));

	XMStoreFloat4x4(&_mainPassCB.Proj, XMMatrixTranspose(proj));
	XMStoreFloat4x4(&_mainPassCB.InvProj, XMMatrixTranspose(invProj));

	_mainPassCB.PrevViewProj = _mainPassCB.ViewProj;
	XMStoreFloat4x4(&_mainPassCB.ViewProj, XMMatrixTranspose(viewProj));
	XMStoreFloat4x4(&_mainPassCB.JitteredViewProj, XMMatrixTranspose(jitteredViewProj));
	XMStoreFloat4x4(&_mainPassCB.InvViewProj, XMMatrixTranspose(invViewProj));

	_mainPassCB.EyePosW = cam.Position;
	_mainPassCB.RenderTargetSize = _render.ToFloat2();
	_mainPassCB.InvRenderTargetSize = _render.InvFloat2();
	_mainPassCB.NearZ = 1.0f;
	_mainPassCB.FarZ = 1000.0f;
	_mainPassCB.TotalTime = gt.TotalTime();
	_mainPassCB.DeltaTime = gt.DeltaTime();
	_mainPassCB.DebugUseBeckmann = 0;
	_mainPassCB.TerrainDebug = _view.Mode == ViewMode::Wireframe ? 1 : 0;
	_mainPassCB.ViewMode = (int)_view.Mode;

	auto currPassCB = _currFrameResource->PassCB.get();
	currPassCB->CopyData(0, _mainPassCB);

	TessellationConstant tess = TessellationConstant();
	auto tessCB = _currFrameResource->TessellationCB.get();
	tessCB->CopyData(0, tess);

	DisplacementConstant disp = DisplacementConstant();
	auto dispCB = _currFrameResource->DisplacementCB.get();
	dispCB->CopyData(0, disp);
}

void Renderer::UpdateLightSB(const GameTimer& gt)
{
	auto* sb = _currFrameResource->LightSB.get();
	UINT count = 0;

	ForEachLight([&](const LightObject& l)
		{
			if (!l.Active) { return; }

			LightConstants c = {};
			c.Strength = l.Color;
			c.FalloffStart = l.FalloffStart;
			c.Direction = l.Direction;
			c.FalloffEnd = l.FalloffEnd;
			c.Position = l.Position;
			c.SpotPower = l.SpotPower;
			c.LightType = (int)l.Type;
			c.SourcesRadius = l.SourceRadius;

			sb->CopyData(count++, c);
		});

	UINT casterIdx = 0;
	const bool hasCaster = FindShadowLight(casterIdx) != nullptr;
	const ShadowMode mode = _currentShadow->GetMode();

	LightInfoConstants info = {};
	info.LightCount = count;
	info.ShadowsEnabled = (hasCaster && mode == ShadowMode::CascadedShadowMap) ? 1 : 0;   // t0,space1 + CalcShadow
	info.RtShadowEnabled = (hasCaster && mode == ShadowMode::RayTraced) ? 1 : 0;           // t1,space1 + маска
	info.RtShadowLight = casterIdx;
	_currFrameResource->LightInfoCB->CopyData(0, info);
}

void Renderer::UpdateTerrainCB(const GameTimer& gt)
{
	const auto data = _terrain->Data();
	if (!data) { return; }
	
	const Camera& cam = _world->MainCamera();
	const float screenH = (float)_display.Height;

	_terrain->UpdateLOD(cam.Position, cam.FovY, screenH, _camFrustum);
	_terrain->UpdateShadowLOD(cam.Position, cam.FovY, screenH);

	assert(_terrain->GetVisibleTiles().size() + _terrain->GetShadowTiles().size() <= MAX_TERRAIN_TILES);

	TerrainConstant terrainBase = TerrainConstant();
	terrainBase.MaskCount = data->MaskCount();
	terrainBase.LayerCount = data->LayerCount();
	terrainBase.WorldSize = { data->WorldSize(), data->WorldSize() };
	terrainBase.WorldOffset = { data->WorldOffset(), data->WorldOffset() };
	terrainBase.HeightScale = data->HeightScale();
	terrainBase.HeightOffset = data->HeightOffset();

	const auto& layers = data->Layers();
	float* layerTileDst = &terrainBase.LayerTile[0].x;
	for (size_t k = 0; k < layers.size(); k++) { layerTileDst[k] = layers[k].TileSize; }

	auto* cb = _currFrameResource->TerrainCB.get();
	UINT i = 0;

	auto writeTile = [&](const TerrainTile& t)
		{
			TerrainConstant c = terrainBase;
			c.TileOrigin = t.Origin;
			c.TileSize = t.Size;
			c.MorphStart = t.MorphStart;
			c.MorphEnd = t.MorphEnd;
			c.LodLevel = t.Depth;
			cb->CopyData(i++, c);
		};

	for (const auto& t : _terrain->GetVisibleTiles()) { writeTile(t); }
	_terrainShadowCBOffset = i;
	for (const auto& t : _terrain->GetShadowTiles()) { writeTile(t); }
}

void Renderer::UpdateInstanceData(const GameTimer& gt)
{
	if (_world->Version() != _builtWorldVersion) { BuildRenderItems(); }

	_opaqueRitems.clear();
	_shadowRitems.clear();

	auto* sb = _currFrameResource->InstanceDataSB.get();
	UINT offset = 0;

	auto write = [&](const MeshObject& o)
		{
			InstanceData d;
			XMStoreFloat4x4(&d.World, XMMatrixTranspose(XMLoadFloat4x4(&o.World)));
			XMStoreFloat4x4(&d.PrevWorld, XMMatrixTranspose(XMLoadFloat4x4(&o.PrevWorld)));
			XMStoreFloat4x4(&d.TexTransform, XMMatrixIdentity());
			sb->CopyData(offset++, d);
		};

	for (auto& ri : _allRitems) { ri->Scratch.clear(); }

	_world->ForEachObject([&](MeshHandle, MeshObject& o)
		{
			for (RenderItem* ri : _modelBatches[o.Model]) { ri->Scratch.push_back(&o); }
		});

	for (auto& ri : _allRitems)
	{
		ri->ShadowInstanceOffset = offset;
		ri->ShadowInstanceCount = (UINT)ri->Scratch.size();
		for (const MeshObject* o : ri->Scratch) { write(*o); }
		if (ri->ShadowInstanceCount > 0) { _shadowRitems.push_back(ri.get()); }
		ri->Scratch.clear();
	}

	_world->QueryVisible(_camFrustum, _visibleObjects);
	_frameStats.VisibleInstances = (UINT)_visibleObjects.size();
	_frameStats.TotalInstances = (UINT)_world->ObjectCount();

	for (MeshHandle id : _visibleObjects)
	{
		const MeshObject* o = _world->Get(id);
		if (!o) { continue; }
		for (RenderItem* ri : _modelBatches[o->Model]) { ri->Scratch.push_back(o); }
	}

	for (auto& ri : _allRitems)
	{
		ri->InstanceOffset = offset;
		ri->VisibleInstanceCount = (UINT)ri->Scratch.size();
		for (const MeshObject* o : ri->Scratch) { write(*o); }
		if (ri->VisibleInstanceCount > 0) { _opaqueRitems.push_back(ri.get()); }
	}

	assert(offset <= 10000 && "InstanceDataSB overflow");
}

void Renderer::BuildRootSignatureGBuffer()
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

	ThrowIfFailed(_device->Device()->CreateRootSignature(0,
		serializedRootSig->GetBufferPointer(),
		serializedRootSig->GetBufferSize(),
		IID_PPV_ARGS(&_rootSignatureGBuffer)
	));
}

void Renderer::BuildRootSignatureLightPass()
{
	CD3DX12_DESCRIPTOR_RANGE gbufferRange;
	gbufferRange.Init(D3D12_DESCRIPTOR_RANGE_TYPE_SRV, 4, 0);

	CD3DX12_DESCRIPTOR_RANGE iblRange;
	iblRange.Init(D3D12_DESCRIPTOR_RANGE_TYPE_SRV, 3, 5);

	CD3DX12_DESCRIPTOR_RANGE velocityRange;
	velocityRange.Init(D3D12_DESCRIPTOR_RANGE_TYPE_SRV, 1, 8);

	CD3DX12_DESCRIPTOR_RANGE exposureRange;
	exposureRange.Init(D3D12_DESCRIPTOR_RANGE_TYPE_SRV, 1, 9);

	CD3DX12_DESCRIPTOR_RANGE shadowRange;
	shadowRange.Init(D3D12_DESCRIPTOR_RANGE_TYPE_SRV, 1, 0, 1);

	CD3DX12_ROOT_PARAMETER slotRootParameter[LightPassRoot::Count];
	slotRootParameter[LightPassRoot::GBuffer].InitAsDescriptorTable(1, &gbufferRange);	               // t0 Albedo // t1 Normal // t2 MatData // t3 Depth
	slotRootParameter[LightPassRoot::Lights].InitAsShaderResourceView(4);                              // t4 LightSB
	slotRootParameter[LightPassRoot::Pass].InitAsConstantBufferView(0);                                // b0 PassCB
	slotRootParameter[LightPassRoot::LightInfo].InitAsConstantBufferView(1);                           // b1 LightInfoCB
	slotRootParameter[LightPassRoot::ShadowCB].InitAsConstantBufferView(2);                            // b2 ShadowCB
	slotRootParameter[LightPassRoot::Atmosphere].InitAsConstantBufferView(3);                          // b3 Atmosphere
	slotRootParameter[LightPassRoot::IBL].InitAsDescriptorTable(1, &iblRange);                         // t6 irradiance, t7 specular, t8 BRDF
	slotRootParameter[LightPassRoot::Velocity].InitAsDescriptorTable(1, &velocityRange);               // t9 velocity
	slotRootParameter[LightPassRoot::Exposure].InitAsDescriptorTable(1, &exposureRange);               // t10 exposure
	slotRootParameter[LightPassRoot::Shadow].InitAsDescriptorTable(1, &shadowRange);                   // t0_1 shadow 

	auto staticSamplers = GetStaticSamplers();

	CD3DX12_ROOT_SIGNATURE_DESC rootSigDesc(LightPassRoot::Count, slotRootParameter, (UINT)staticSamplers.size(), staticSamplers.data(), D3D12_ROOT_SIGNATURE_FLAG_NONE);

	ComPtr<ID3DBlob> serializedRootSig = nullptr;
	ComPtr<ID3DBlob> errorBlob = nullptr;
	HRESULT hr = D3D12SerializeRootSignature(&rootSigDesc, D3D_ROOT_SIGNATURE_VERSION_1, serializedRootSig.GetAddressOf(), errorBlob.GetAddressOf());

	if (errorBlob != nullptr)
		OutputDebugStringA((char*)errorBlob->GetBufferPointer());

	ThrowIfFailed(hr);
	ThrowIfFailed(_device->Device()->CreateRootSignature(0,
		serializedRootSig->GetBufferPointer(),
		serializedRootSig->GetBufferSize(),
		IID_PPV_ARGS(&_rootSignatureLightPass)));
}

void Renderer::BuildRootSignatureTerrainPass()
{
	CD3DX12_DESCRIPTOR_RANGE texRange;
	texRange.Init(D3D12_DESCRIPTOR_RANGE_TYPE_SRV, 3, 0);   // 3 SRV

	CD3DX12_ROOT_PARAMETER slotRootParameter[4];
	slotRootParameter[0].InitAsDescriptorTable(1, &texRange, D3D12_SHADER_VISIBILITY_ALL); // t0, t1, t3
	slotRootParameter[1].InitAsConstantBufferView(0);   // b0 cbPass
	slotRootParameter[2].InitAsConstantBufferView(4);   // b4 cbTerrain
	slotRootParameter[3].InitAsConstantBufferView(1);

	auto staticSamplers = GetStaticSamplers();

	CD3DX12_ROOT_SIGNATURE_DESC rootSigDesc(4, slotRootParameter, (UINT)staticSamplers.size(), staticSamplers.data(), D3D12_ROOT_SIGNATURE_FLAG_ALLOW_INPUT_ASSEMBLER_INPUT_LAYOUT);

	ComPtr<ID3DBlob> serializedRootSig = nullptr;
	ComPtr<ID3DBlob> errorBlob = nullptr;
	HRESULT hr = D3D12SerializeRootSignature(&rootSigDesc, D3D_ROOT_SIGNATURE_VERSION_1, serializedRootSig.GetAddressOf(), errorBlob.GetAddressOf());

	if (errorBlob != nullptr)
	{
		OutputDebugStringA((char*)errorBlob->GetBufferPointer());
	}

	ThrowIfFailed(hr);

	ThrowIfFailed(_device->Device()->CreateRootSignature(0,
		serializedRootSig->GetBufferPointer(),
		serializedRootSig->GetBufferSize(),
		IID_PPV_ARGS(&_rootSignatureTerrainPass)
	));
}

void Renderer::BuildGBufferPSO()
{
	D3D12_GRAPHICS_PIPELINE_STATE_DESC psoDesc = {};
	ZeroMemory(&psoDesc, sizeof(D3D12_GRAPHICS_PIPELINE_STATE_DESC));

	psoDesc.InputLayout = { _inputLayout.data(), (UINT)_inputLayout.size() };
	psoDesc.pRootSignature = _rootSignatureGBuffer.Get();

	psoDesc.VS =
	{
		reinterpret_cast<BYTE*>(_shaders["gbufferVS"]->GetBufferPointer()),
		_shaders["gbufferVS"]->GetBufferSize()
	};
	psoDesc.HS =
	{
		reinterpret_cast<BYTE*>(_shaders["gbufferHS"]->GetBufferPointer()),
		_shaders["gbufferHS"]->GetBufferSize()
	};
	psoDesc.DS =
	{
		reinterpret_cast<BYTE*>(_shaders["gbufferDS"]->GetBufferPointer()),
		_shaders["gbufferDS"]->GetBufferSize()
	};
	psoDesc.PS =
	{
		reinterpret_cast<BYTE*>(_shaders["gbufferPS"]->GetBufferPointer()),
		_shaders["gbufferPS"]->GetBufferSize()
	};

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

	ThrowIfFailed(_device->Device()->CreateGraphicsPipelineState(&psoDesc, IID_PPV_ARGS(&_psos["gbuffer"])));

	psoDesc.RasterizerState.FillMode = D3D12_FILL_MODE_WIREFRAME;
	ThrowIfFailed(_device->Device()->CreateGraphicsPipelineState(&psoDesc, IID_PPV_ARGS(&_psos["gbufferWire"])));
}

void Renderer::BuildLightPassPSO()
{
	CD3DX12_BLEND_DESC blendDesc(D3D12_DEFAULT);

	CD3DX12_DEPTH_STENCIL_DESC dsDesc(D3D12_DEFAULT);
	dsDesc.DepthEnable = FALSE;
	dsDesc.DepthWriteMask = D3D12_DEPTH_WRITE_MASK_ZERO;
	dsDesc.DepthFunc = D3D12_COMPARISON_FUNC_ALWAYS;

	D3D12_GRAPHICS_PIPELINE_STATE_DESC psoDesc = {};
	ZeroMemory(&psoDesc, sizeof(D3D12_GRAPHICS_PIPELINE_STATE_DESC));

	psoDesc.InputLayout = { nullptr, 0 };
	psoDesc.pRootSignature = _rootSignatureLightPass.Get();
	psoDesc.BlendState = blendDesc;
	psoDesc.DepthStencilState = dsDesc;
	psoDesc.RasterizerState = CD3DX12_RASTERIZER_DESC(D3D12_DEFAULT);

	psoDesc.VS =
	{
		reinterpret_cast<BYTE*>(_shaders["lightVS"]->GetBufferPointer()),
		_shaders["lightVS"]->GetBufferSize()
	};

	psoDesc.PS =
	{
		reinterpret_cast<BYTE*>(_shaders["lightPS"]->GetBufferPointer()),
		_shaders["lightPS"]->GetBufferSize()
	};

	psoDesc.SampleMask = UINT_MAX;
	psoDesc.PrimitiveTopologyType = D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;

	psoDesc.NumRenderTargets = 1;
	psoDesc.SampleDesc.Count = 1;
	psoDesc.SampleDesc.Quality = 0;

	psoDesc.RTVFormats[0] = HDR_FORMAT;
	psoDesc.DSVFormat = GBuffer::DEPTH_DSV_FORMAT;

	ThrowIfFailed(_device->Device()->CreateGraphicsPipelineState(&psoDesc, IID_PPV_ARGS(&_psos["lightPass"])));
	
}

void Renderer::BuildTerrainPassPSO()
{
	D3D12_GRAPHICS_PIPELINE_STATE_DESC psoDesc = {};
	ZeroMemory(&psoDesc, sizeof(D3D12_GRAPHICS_PIPELINE_STATE_DESC));

	psoDesc.InputLayout = { _inputLayout.data(), (UINT)_inputLayout.size() };
	psoDesc.pRootSignature = _rootSignatureTerrainPass.Get();

	psoDesc.VS =
	{
		reinterpret_cast<BYTE*>(_shaders["terrainVS"]->GetBufferPointer()),
		_shaders["terrainVS"]->GetBufferSize()
	};
	psoDesc.PS =
	{
		reinterpret_cast<BYTE*>(_shaders["terrainPS"]->GetBufferPointer()),
		_shaders["terrainPS"]->GetBufferSize()
	};

	psoDesc.RasterizerState = CD3DX12_RASTERIZER_DESC(D3D12_DEFAULT);
	psoDesc.BlendState = CD3DX12_BLEND_DESC(D3D12_DEFAULT);
	psoDesc.DepthStencilState = CD3DX12_DEPTH_STENCIL_DESC(D3D12_DEFAULT);

	psoDesc.PrimitiveTopologyType = D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;

	psoDesc.SampleMask = UINT_MAX;
	psoDesc.SampleDesc.Count = 1;
	psoDesc.SampleDesc.Quality = 0;

	psoDesc.NumRenderTargets = 4;
	psoDesc.RTVFormats[0] = DXGI_FORMAT_R8G8B8A8_UNORM;       // Albedo
	psoDesc.RTVFormats[1] = DXGI_FORMAT_R32G32B32A32_FLOAT;   // Normal
	psoDesc.RTVFormats[2] = DXGI_FORMAT_R8G8B8A8_UNORM;       // MatData
	psoDesc.RTVFormats[3] = DXGI_FORMAT_R16G16_FLOAT;         // Velocity 

	psoDesc.DSVFormat = GBuffer::DEPTH_DSV_FORMAT;

	auto& ds = psoDesc.DepthStencilState;
	ds.StencilEnable = TRUE;
	ds.StencilReadMask = 0xFF;
	ds.StencilWriteMask = 0xFF;
	ds.FrontFace = { D3D12_STENCIL_OP_KEEP, D3D12_STENCIL_OP_KEEP, D3D12_STENCIL_OP_REPLACE, D3D12_COMPARISON_FUNC_ALWAYS };
	ds.BackFace = ds.FrontFace;

	ThrowIfFailed(_device->Device()->CreateGraphicsPipelineState(&psoDesc, IID_PPV_ARGS(&_psos["terrain"])));

	psoDesc.RasterizerState.FillMode = D3D12_FILL_MODE_WIREFRAME;
	ds.StencilEnable = FALSE;
	ThrowIfFailed(_device->Device()->CreateGraphicsPipelineState(&psoDesc, IID_PPV_ARGS(&_psos["terrainWire"])));

	psoDesc.VS =
	{ 
		reinterpret_cast<BYTE*>(_shaders["terrainShadowVS"]->GetBufferPointer()),
		_shaders["terrainShadowVS"]->GetBufferSize()
	};
	psoDesc.PS = { nullptr, 0 };

	psoDesc.NumRenderTargets = 0;
	for (int i = 0; i < 8; i++) { psoDesc.RTVFormats[i] = DXGI_FORMAT_UNKNOWN; }

	psoDesc.DSVFormat = CascadeShadow::DEPTH_DSV_FORMAT;
	psoDesc.RasterizerState.FillMode = D3D12_FILL_MODE_SOLID;
	psoDesc.RasterizerState.DepthBias = 5000;
	psoDesc.RasterizerState.SlopeScaledDepthBias = 1.5f;
	psoDesc.RasterizerState.DepthClipEnable = FALSE;
	psoDesc.RasterizerState.CullMode = D3D12_CULL_MODE_NONE;

	ThrowIfFailed(_device->Device()->CreateGraphicsPipelineState(&psoDesc, IID_PPV_ARGS(&_psos["terrainShadow"])));
}

void Renderer::BuildShadersAndInputLayout()
{
	_shaders["gbufferVS"] = D3DUtil::CompileShader(LOCAL_PATH_W + L"Shaders/GBuffer.hlsl", nullptr, "VS", "vs_5_1");
	_shaders["gbufferPS"] = D3DUtil::CompileShader(LOCAL_PATH_W + L"Shaders/GBuffer.hlsl", nullptr, "PS", "ps_5_1");

	_shaders["gbufferHS"] = D3DUtil::CompileShader(LOCAL_PATH_W + L"Shaders/GBufferHS.hlsl", nullptr, "HS", "hs_5_1");
	_shaders["gbufferDS"] = D3DUtil::CompileShader(LOCAL_PATH_W + L"Shaders/GBufferDS.hlsl", nullptr, "DS", "ds_5_1");

	_shaders["lightVS"] = D3DUtil::CompileShader(LOCAL_PATH_W + L"Shaders/LightPass.hlsl", nullptr, "VS", "vs_5_1");
	_shaders["lightPS"] = D3DUtil::CompileShader(LOCAL_PATH_W + L"Shaders/LightPass.hlsl", nullptr, "PS", "ps_5_1");

	_shaders["terrainVS"] = D3DUtil::CompileShader(LOCAL_PATH_W + L"Shaders/" + TERRAIN_FOLDER_W + L"Terrain.hlsl", nullptr, "VS", "vs_5_1");
	_shaders["terrainShadowVS"] = D3DUtil::CompileShader(LOCAL_PATH_W + L"Shaders/" + TERRAIN_FOLDER_W + L"Terrain.hlsl", nullptr, "VS_Shadow", "vs_5_1");
	_shaders["terrainPS"] = D3DUtil::CompileShader(LOCAL_PATH_W + L"Shaders/" + TERRAIN_FOLDER_W + L"Terrain.hlsl", nullptr, "PS", "ps_5_1");

	_inputLayout =
	{
		{ "POSITION", 0, DXGI_FORMAT_R32G32B32_FLOAT,    0, 0,  D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0 },
		{ "NORMAL",   0, DXGI_FORMAT_R32G32B32_FLOAT,    0, 12, D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0 },
		{ "TANGENT",  0, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, 24, D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0 },
		{ "TEXCOORD", 0, DXGI_FORMAT_R32G32_FLOAT,       0, 40, D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0 }
	};
}

void Renderer::BuildFrameResources()
{
	int dirLightCount = 0;
	for (const auto& light : _world->Lights())
	{
		if (light.Type == LightType::Directional)
		{
			dirLightCount++;
		}
	}

	for (UINT i = 0; i < GraphicsDevice::FRAME_COUNT; ++i)
	{
		_frameResources.push_back(std::make_unique<FrameResource>(_device->Device(), 1, AssetManager::MAX_MATERIALS,
																						std::max<UINT>(1, (UINT)_world->Lights().size() + 1),
																						std::max<UINT>(1, dirLightCount) * CascadeShadow::CASCADE_COUNT));
	}
}

void Renderer::BuildRenderItems()
{
	_allRitems.clear();
	_opaqueRitems.clear();

	std::map<std::tuple<const MeshGeometry*, uint32_t, uint32_t, uint32_t>, RenderItem*> byKey;

	_world->ForEachObject([&](MeshHandle, MeshObject& obj)
		{
			if (_modelBatches.count(obj.Model)) { return; }

			const Model* model = _assets->GetModel(obj.Model);
			if (!model || !model->Mesh) { return; }

			std::vector<RenderItem*>& batches = _modelBatches[obj.Model];

			for (const Model::Part& part : model->Parts)
			{
				auto key = std::make_tuple(model->Mesh.get(), part.Submesh, part.Material.Index, part.Material.Generation);

				auto it = byKey.find(key);
				if (it == byKey.end())
				{
					auto ri = std::make_unique<RenderItem>();
					const Submesh& sub = model->Mesh->Submeshes[part.Submesh];

					ri->Geo = model->Mesh.get();
					ri->SubmeshIndex = part.Submesh;
					ri->Material = part.Material;
					ri->IndexCount = sub.IndexCount;
					ri->StartIndexLocation = sub.StartIndexLocation;
					ri->BaseVertexLocation = sub.BaseVertexLocation;
					ri->UsedPso = "opaque";

					it = byKey.emplace(key, ri.get()).first;
					_allRitems.push_back(std::move(ri));
				}

				batches.push_back(it->second);
			}
		});

	_builtWorldVersion = _world->Version();
}

void Renderer::DrawRenderItems(ID3D12GraphicsCommandList* cmdList, const std::vector<RenderItem*>& ritems)
{
	cmdList->SetPipelineState(_psos[_view.Mode == ViewMode::Wireframe ? "gbufferWire" : "gbuffer"].Get());
	cmdList->SetGraphicsRootSignature(_rootSignatureGBuffer.Get());

	auto passCB = _currFrameResource->PassCB->Resource();
	auto tessCB = _currFrameResource->TessellationCB->Resource();
	auto dispCB = _currFrameResource->DisplacementCB->Resource();

	cmdList->SetGraphicsRootConstantBufferView(6, passCB->GetGPUVirtualAddress());  // b0
	cmdList->SetGraphicsRootConstantBufferView(8, tessCB->GetGPUVirtualAddress());  // b2
	cmdList->SetGraphicsRootConstantBufferView(9, dispCB->GetGPUVirtualAddress());  // b3

	cmdList->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_3_CONTROL_POINT_PATCHLIST);

	auto matCB = _currFrameResource->MaterialCB->Resource();
	UINT matCBByteSize = D3DUtil::CalcConstantBufferSize(sizeof(MaterialConstants));

	auto instanceBuffer = _currFrameResource->InstanceDataSB->Resource();
	UINT instanceByteSize = sizeof(InstanceData);

	for (RenderItem* ri : ritems)
	{
		if (!ri || ri->VisibleInstanceCount == 0) { continue; }

		const Material* mat = _assets->GetMaterial(ri->Material);
		if (!mat) { continue; }

		auto vertexBuffer = ri->Geo->VertexBufferView();
		cmdList->IASetVertexBuffers(0, 1, &vertexBuffer);

		auto indexBuffer = ri->Geo->IndexBufferView();
		cmdList->IASetIndexBuffer(&indexBuffer);

		cmdList->SetGraphicsRootDescriptorTable(0, _assets->Textures().Srv(mat->AlbedoMap, DefaultTex::Albedo));                  // t0 albedo
		cmdList->SetGraphicsRootDescriptorTable(1, _assets->Textures().Srv(mat->NormalMap, DefaultTex::Normal));                  // t1 normal
		cmdList->SetGraphicsRootDescriptorTable(2, _assets->Textures().Srv(mat->MetallicMap, DefaultTex::Metallic));              // t2 metallic
		cmdList->SetGraphicsRootDescriptorTable(3, _assets->Textures().Srv(mat->RoughnessMap, DefaultTex::Roughness));            // t3 roughness
		cmdList->SetGraphicsRootDescriptorTable(4, _assets->Textures().Srv(mat->AOMap, DefaultTex::AO));                          // t4 ao
		cmdList->SetGraphicsRootDescriptorTable(5, _assets->Textures().Srv(mat->DisplacementMap, DefaultTex::Displacement));      // t5 displacement

		D3D12_GPU_VIRTUAL_ADDRESS matCBAddr = matCB->GetGPUVirtualAddress() + ri->Material.Index * matCBByteSize;
		cmdList->SetGraphicsRootConstantBufferView(7, matCBAddr);    // b1 cbMaterial

		D3D12_GPU_VIRTUAL_ADDRESS instAddr = instanceBuffer->GetGPUVirtualAddress() + ri->InstanceOffset * instanceByteSize;
		cmdList->SetGraphicsRootShaderResourceView(10, instAddr);    // t3 space1

		cmdList->DrawIndexedInstanced(ri->IndexCount, ri->VisibleInstanceCount, ri->StartIndexLocation, ri->BaseVertexLocation, 0);
		
		_frameStats.DrawCalls++;
		_frameStats.Triangles += ri->IndexCount / 3 * ri->VisibleInstanceCount;
	}
}

void Renderer::DrawCascade(D3D12_GPU_VIRTUAL_ADDRESS cascadeCB)
{
	DrawRenderItemsShadow(cascadeCB);

	if (_renderSettings.Shadow.EnableTerrainShadow)
	{
		DrawTerrainShadow(cascadeCB);
	}
}

void Renderer::DrawRenderItemsShadow(const D3D12_GPU_VIRTUAL_ADDRESS& cascadeCB)
{
	ID3D12GraphicsCommandList* l = _device->CommandList();

	auto instanceBuffer = _currFrameResource->InstanceDataSB->Resource();
	UINT instanceByteSize = sizeof(InstanceData);

	for (RenderItem* ri : _shadowRitems)
	{
		if (!ri || ri->ShadowInstanceCount == 0) { continue; }

		auto vertexBuffer = ri->Geo->VertexBufferView();
		l->IASetVertexBuffers(0, 1, &vertexBuffer);

		auto indexBuffer = ri->Geo->IndexBufferView();
		l->IASetIndexBuffer(&indexBuffer);

		D3D12_GPU_VIRTUAL_ADDRESS instAddress = instanceBuffer->GetGPUVirtualAddress() + (ri->ShadowInstanceOffset * instanceByteSize);
		l->SetGraphicsRootShaderResourceView(0, instAddress);

		l->DrawIndexedInstanced(ri->IndexCount, ri->ShadowInstanceCount, ri->StartIndexLocation, ri->BaseVertexLocation, 0);
	
		_frameStats.ShadowDraws++;
	}
}

void Renderer::DrawTerrain(ID3D12GraphicsCommandList* cmdList)
{
	if (!_terrain->Data()) { return; }

	cmdList->SetPipelineState(_psos[_view.Mode == ViewMode::Wireframe ? "terrainWire" : "terrain"].Get());
	cmdList->OMSetStencilRef(TerrainRenderer::STENCIL_TERRAIN);
	cmdList->SetGraphicsRootSignature(_rootSignatureTerrainPass.Get());
	cmdList->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);

	cmdList->SetGraphicsRootDescriptorTable(0, _terrain->Data()->Srv().Gpu());

	auto passCB = _currFrameResource->PassCB->Resource();
	cmdList->SetGraphicsRootConstantBufferView(1, passCB->GetGPUVirtualAddress()); // b0

	UINT tileCbSize = D3DUtil::CalcConstantBufferSize(sizeof(TerrainConstant));
	auto terrainCB = _currFrameResource->TerrainCB->Resource();

	const MeshGeometry* mesh = _terrain->GetTileMesh();

	auto vbv = mesh->VertexBufferView();
	auto ibv = mesh->IndexBufferView();
	cmdList->IASetVertexBuffers(0, 1, &vbv);
	cmdList->IASetIndexBuffer(&ibv);

	for (UINT tileIndex = 0; tileIndex < _terrain->GetVisibleTiles().size(); tileIndex++)
	{
		cmdList->SetGraphicsRootConstantBufferView(2, terrainCB->GetGPUVirtualAddress() + tileIndex * tileCbSize); // b4

		cmdList->DrawIndexedInstanced(mesh->Submeshes[0].IndexCount, 1, 0, 0, 0);

		_frameStats.TerrainTiles++;
	}
}

void Renderer::DrawTerrainShadow(const D3D12_GPU_VIRTUAL_ADDRESS& cascadeCB)
{
	if (!_terrain->Data()) { return; }

	ID3D12GraphicsCommandList* l = _device->CommandList();

	l->SetPipelineState(_psos["terrainShadow"].Get());
	l->SetGraphicsRootSignature(_rootSignatureTerrainPass.Get());
	l->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);

	l->SetGraphicsRootDescriptorTable(0, _terrain->Data()->Srv().Gpu());
	l->SetGraphicsRootConstantBufferView(3, cascadeCB);

	auto passCB = _currFrameResource->PassCB->Resource();
	l->SetGraphicsRootConstantBufferView(1, passCB->GetGPUVirtualAddress()); // b0

	UINT tileCbSize = D3DUtil::CalcConstantBufferSize(sizeof(TerrainConstant));
	auto terrainCB = _currFrameResource->TerrainCB->Resource();

	const MeshGeometry* mesh = _terrain->GetTileMesh();

	auto vbv = mesh->VertexBufferView();
	auto ibv = mesh->IndexBufferView();
	l->IASetVertexBuffers(0, 1, &vbv);
	l->IASetIndexBuffer(&ibv);

	const auto& tiles = _terrain->GetShadowTiles();
	for (UINT t = 0; t < (UINT)tiles.size(); t++)
	{
		UINT cbIndex = _terrainShadowCBOffset + t;
		l->SetGraphicsRootConstantBufferView(2, terrainCB->GetGPUVirtualAddress() + cbIndex * tileCbSize);
		l->DrawIndexedInstanced(mesh->Submeshes[0].IndexCount, 1, 0, 0, 0);

		_frameStats.ShadowDraws++;
	}
}

std::array<const CD3DX12_STATIC_SAMPLER_DESC, 7> Renderer::GetStaticSamplers()
{
	const CD3DX12_STATIC_SAMPLER_DESC pointWrap(
		0, // shaderRegister
		D3D12_FILTER_MIN_MAG_MIP_POINT, // filter
		D3D12_TEXTURE_ADDRESS_MODE_WRAP,  // addressU
		D3D12_TEXTURE_ADDRESS_MODE_WRAP,  // addressV
		D3D12_TEXTURE_ADDRESS_MODE_WRAP); // addressW

	const CD3DX12_STATIC_SAMPLER_DESC pointClamp(
		1, // shaderRegister
		D3D12_FILTER_MIN_MAG_MIP_POINT, // filter
		D3D12_TEXTURE_ADDRESS_MODE_CLAMP,  // addressU
		D3D12_TEXTURE_ADDRESS_MODE_CLAMP,  // addressV
		D3D12_TEXTURE_ADDRESS_MODE_CLAMP); // addressW

	const CD3DX12_STATIC_SAMPLER_DESC linearWrap(
		2, // shaderRegister
		D3D12_FILTER_MIN_MAG_MIP_LINEAR, // filter
		D3D12_TEXTURE_ADDRESS_MODE_WRAP,  // addressU
		D3D12_TEXTURE_ADDRESS_MODE_WRAP,  // addressV
		D3D12_TEXTURE_ADDRESS_MODE_WRAP); // addressW

	const CD3DX12_STATIC_SAMPLER_DESC linearClamp(
		3, // shaderRegister
		D3D12_FILTER_MIN_MAG_MIP_LINEAR, // filter
		D3D12_TEXTURE_ADDRESS_MODE_CLAMP,  // addressU
		D3D12_TEXTURE_ADDRESS_MODE_CLAMP,  // addressV
		D3D12_TEXTURE_ADDRESS_MODE_CLAMP); // addressW

	const CD3DX12_STATIC_SAMPLER_DESC anisotropicWrap(
		4, // shaderRegister
		D3D12_FILTER_ANISOTROPIC, // filter
		D3D12_TEXTURE_ADDRESS_MODE_WRAP,  // addressU
		D3D12_TEXTURE_ADDRESS_MODE_WRAP,  // addressV
		D3D12_TEXTURE_ADDRESS_MODE_WRAP,  // addressW
		0.0f,                             // mipLODBias
		8);                               // maxAnisotropy

	const CD3DX12_STATIC_SAMPLER_DESC anisotropicClamp(
		5, // shaderRegister
		D3D12_FILTER_ANISOTROPIC, // filter
		D3D12_TEXTURE_ADDRESS_MODE_CLAMP,  // addressU
		D3D12_TEXTURE_ADDRESS_MODE_CLAMP,  // addressV
		D3D12_TEXTURE_ADDRESS_MODE_CLAMP,  // addressW
		0.0f,                              // mipLODBias
		8);                                // maxAnisotropy

	const CD3DX12_STATIC_SAMPLER_DESC shadow(
		6,
		D3D12_FILTER_COMPARISON_MIN_MAG_LINEAR_MIP_POINT,
		D3D12_TEXTURE_ADDRESS_MODE_BORDER,
		D3D12_TEXTURE_ADDRESS_MODE_BORDER,
		D3D12_TEXTURE_ADDRESS_MODE_BORDER,
		0.0f,
		16,
		D3D12_COMPARISON_FUNC_LESS_EQUAL,
		D3D12_STATIC_BORDER_COLOR_OPAQUE_BLACK);

	return {
		pointWrap, pointClamp,
		linearWrap, linearClamp,
		anisotropicWrap, anisotropicClamp, shadow };
}

bool Renderer::CanImplementRayTracing()
{
	ComPtr<ID3D12Device5> device5;
	if (FAILED(_device->Device()->QueryInterface(IID_PPV_ARGS(&device5))))
	{
		std::cerr << "[DXR] ID3D12Device5 not supporte!\n";
		return false;
	}

	ComPtr<ID3D12GraphicsCommandList4> cmdList4;
	if (FAILED(_device->CommandList()->QueryInterface(IID_PPV_ARGS(&cmdList4))))
	{
		std::cerr << "[DXR] ID3D12GraphicsCommandList4 not supported!\n";
		return false;
	}

	D3D12_FEATURE_DATA_D3D12_OPTIONS5 opt5 = {};
	HRESULT hr = device5->CheckFeatureSupport(D3D12_FEATURE_D3D12_OPTIONS5, &opt5, sizeof(opt5));

	if (FAILED(hr) || opt5.RaytracingTier < D3D12_RAYTRACING_TIER_1_0)
	{
		std::cerr << "DXR not supported. Error: " << static_cast<int>(hr) << '\n';
		return false;
	}

	return true;
}

AntiAliasing* Renderer::GetAAByMode(AASettings::AAMode mode)
{
	switch (mode)
	{
	case AASettings::AAMode::None:
		return static_cast<AntiAliasing*>(_noAA.get());
	case AASettings::AAMode::TAA:
		return static_cast<AntiAliasing*>(_TAA.get());
	case AASettings::AAMode::DLAA:
		return static_cast<AntiAliasing*>(_DLAA.get());
	default:
		return nullptr;
	}
}

ShadowTechnique* Renderer::GetShadowTechniqueByMode(ShadowMode mode)
{
	switch (mode)
	{
	case ShadowMode::None:
		return static_cast<ShadowTechnique*>(_noShadow.get());
	case ShadowMode::CascadedShadowMap:
		return static_cast<ShadowTechnique*>(_cascadeShadow.get());
	case ShadowMode::RayTraced:
		return static_cast<ShadowTechnique*>(_rtShadow.get());
	default:
		return nullptr;
	}
}
