#ifndef RAY_TRACING_SHADOW_HPP
#define RAY_TRACING_SHADOW_HPP

#include "BLAS.h"
#include "GBuffer.h"
#include "World.h"
#include "AssetManager.h"
#include "SlotPool.h"
#include "ShadowTechnique.h"

class RayTracingShadow : public ShadowTechnique
{
private:
	struct Tlas { ComPtr<ID3D12Resource> Result; };

	enum MaskId { MASK_RAW = 0, MASK_A = 1, MASK_B = 2, MASK_COUNT = 3 };
	static constexpr D3D12_RESOURCE_STATES MASK_SRV_STATE = D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE | D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE;

	static constexpr UINT RECORD_STRIDE = 64;
	static constexpr UINT TABLE_SIZE = 3 * RECORD_STRIDE;

public:
	RayTracingShadow(ShadowConfig& config, GraphicsDevice& device, World& world, AssetManager& assets, GBuffer& gbuffer);

	ShadowMode GetMode() const override { return ShadowMode::RayTraced; }
	ShadowStage Stage() const override { return ShadowStage::AfterGeometry; }

	void OnConfigChanged(GraphicsDevice& device, const ShadowConfig& config) override;
	void Update(const ShadowContext& ctx) override;
	void Render(const ShadowContext& ctx) override;

	DescriptorRange LightingTable() const override { return _table; }

private:
	void BuildResources(ID3D12Device* device);
	void BuildViews(ID3D12Device* device);

	void BuildShadowPipline(ID3D12Device* device);
	void BuildFilterPipeline(ID3D12Device* device);

	void BuildBlas(GraphicsDevice& device, AssetManager& assets);

	void UpdateConstantBuffer(const ShadowContext& ctx);
	void UpdateTlas(const ShadowContext& ctx);
	void BuildTlasAccelerationStructure(GraphicsDevice& device, D3D12_GPU_VIRTUAL_ADDRESS instanceBufferAddress, UINT instanceCount);

private:
	UINT MaskSrvIdx(UINT i) const { return i * 2; }
	UINT MaskUavIdx(UINT i) const { return i * 2 + 1; }

private:
	World& _world;
	AssetManager& _assets;
	GBuffer& _gbuffer;

	Resolution _renderRes;
	RayTracingShadowConstant _rtShadowConstant = {};
	bool _hasLight = false;

	SlotPool<Blas> _blases;
	Tlas _tlas;

	UINT _frameCount = 0;

private:
	ComPtr<ID3D12Resource> _shaderTable;

	ComPtr<ID3D12Resource> _mask[MASK_COUNT];
	DescriptorRange _maskViews;
	DescriptorRange _table;

private:
	ComPtr<ID3D12RootSignature> _shadowRootSignature;
	ComPtr<ID3D12StateObject> _shadowRtPso;

	ComPtr<ID3D12RootSignature> _filterRootSig;
	ComPtr<ID3D12PipelineState> _filterPso[4];
};

#endif // !RAY_TRACING_SHADOW_HPP