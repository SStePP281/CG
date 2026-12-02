#ifndef RAY_TRACING_HPP
#define RAY_TRACING_HPP

#include <d3d12.h>
#include <wrl/client.h>
#include "DescriptorHeap.h"
#include "GraphicsDevice.h"
#include "RenderSettings.h"
#include "SlotPool.h"
#include "BLAS.h"
#include "AssetManager.h"
#include "World.h"
#include "UploadBuffer.h"
#include "FrameResource.h"

using Microsoft::WRL::ComPtr;

class RayTracing
{
	struct Tlas
	{
		ComPtr<ID3D12Resource> Result;
		ComPtr<ID3D12Resource> InstanceBuffer;
	};

static constexpr UINT RECORD_STRIDE = 64;
static constexpr UINT TABLE_SIZE = 3 * RECORD_STRIDE;


public:
	static bool CanImplementTechnology(GraphicsDevice& device);

public:
	explicit RayTracing(GraphicsDevice& device, Resolution& renderRes);
	void OnResize(GraphicsDevice& device, Resolution& renderRes);

public:
	void BuildBlasForMesh(GraphicsDevice& device, AssetManager& assetManager);
	void BuildTlas(GraphicsDevice& device, World& world, AssetManager& assetManager, UploadBuffer<D3D12_RAYTRACING_INSTANCE_DESC>* tlasSB);

public:
	void DispatchShadows(GraphicsDevice& device, D3D12_GPU_VIRTUAL_ADDRESS passCb, D3D12_GPU_VIRTUAL_ADDRESS rtShadowCb, ID3D12Resource* depth, DescriptorRange depthSrv);

public:
	DescriptorRange ShadowMaskSrv() const { return _shadowSrvUav.Sub(0); }
	DescriptorRange ShadowMaskUav() const { return _shadowSrvUav.Sub(1); }

private:
	void BuildResources(ID3D12Device* device, Resolution& renderRes);
	void BuildViews(ID3D12Device* device);

	ComPtr<ID3D12Resource> CreateBufferResources(ID3D12Device* device, UINT64 size, D3D12_RESOURCE_FLAGS flags, D3D12_RESOURCE_STATES initialState);
	void BuildTlasAccelerationStructure(GraphicsDevice& device, D3D12_GPU_VIRTUAL_ADDRESS instanceBufferAddress, UINT instanceCount);

private:
	Resolution _renderRes;

	SlotPool<Blas> _blases;
	Tlas _tlas;

private:
	ComPtr<ID3D12Resource> _shaderTable;

	ComPtr<ID3D12Resource> _shadowMask;
	DescriptorRange _shadowSrvUav;

private:
	void BuildRootSignature(ID3D12Device* device);
	void BuildPSO(ID3D12Device* device);

private:
	ComPtr<ID3D12RootSignature> _rootSignature;
	ComPtr<ID3D12StateObject> _rtpso;
};

#endif // !RAY_TRACING_HPP
