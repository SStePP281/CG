#include "RayTracing.h"
#include <stdexcept>
#include <d3dx12.h>
#include "ThrowIfFaild.h"
#include "UploadBuffer.h"
#include <dxcapi.h>
#include "PathManager.h"

bool RayTracing::CanImplementTechnology(GraphicsDevice& device)
{
	ComPtr<ID3D12Device5> device5;
	if (FAILED(device.Device()->QueryInterface(IID_PPV_ARGS(&device5))))
	{
		throw std::runtime_error("ID3D12Device5 not supported (old Windows / driver)");
		return false;
	}

	ComPtr<ID3D12GraphicsCommandList4> cmdList4;
	if (FAILED(device.CommandList()->QueryInterface(IID_PPV_ARGS(&cmdList4))))
	{
		throw std::runtime_error("ID3D12GraphicsCommandList4 not supported");
		return false;
	}

	D3D12_FEATURE_DATA_D3D12_OPTIONS5 opt5 = {};
	HRESULT hr = device5->CheckFeatureSupport(D3D12_FEATURE_D3D12_OPTIONS5, &opt5, sizeof(opt5));

	if (FAILED(hr) || opt5.RaytracingTier < D3D12_RAYTRACING_TIER_1_0)
	{
		throw std::runtime_error("DXR not supported");
		return false;
	}

	return true;
}

RayTracing::RayTracing(GraphicsDevice& device, Resolution& renderRes) : _renderRes(renderRes)
{
	_shadowSrvUav = device.Srv().Allocate(2);

	BuildResources(device.Device(), renderRes);
	BuildViews(device.Device());

	BuildRootSignature(device.Device());
	BuildPSO(device.Device());
}

void RayTracing::OnResize(GraphicsDevice& device, Resolution& renderRes)
{
    device.Release().Push(std::move(_shadowMask));
    _shadowSrvUav = device.ReallocateSrv(_shadowSrvUav);

    _renderRes = renderRes;

    BuildResources(device.Device(), renderRes);
    BuildViews(device.Device());
}

void RayTracing::BuildBlasForMesh(GraphicsDevice& device, AssetManager& assetManager)
{
    ID3D12Device5* d5 = nullptr;
    ThrowIfFailed(device.Device()->QueryInterface(IID_PPV_ARGS(&d5)));

    ID3D12GraphicsCommandList4* cmdList4 = nullptr;
    ThrowIfFailed(device.CommandList()->QueryInterface(IID_PPV_ARGS(&cmdList4)));

    auto CreateBlas = [&](const MeshGeometry& mesh, uint32_t subIndex) -> std::unique_ptr<Blas>
        {
            const Submesh& submesh = mesh.Submeshes[subIndex];
            const UINT indexSize = mesh.IndexFormat == DXGI_FORMAT_R16_UINT ? 2 : 4;

            assert(submesh.IndexCount > 0);
            assert(submesh.IndexCount % 3 == 0);

            D3D12_RAYTRACING_GEOMETRY_DESC geometryDesc = {};
            geometryDesc.Type = D3D12_RAYTRACING_GEOMETRY_TYPE_TRIANGLES;
            geometryDesc.Flags = D3D12_RAYTRACING_GEOMETRY_FLAG_OPAQUE;

            const UINT totalVertices = mesh.VertexBufferByteSize / mesh.VertexByteStride;
            const UINT64 baseOffset = (UINT64)submesh.BaseVertexLocation * mesh.VertexByteStride;

            auto& triangles = geometryDesc.Triangles;
            triangles.VertexBuffer.StartAddress = mesh.VertexBufferGPU->GetGPUVirtualAddress() + baseOffset;
            triangles.VertexBuffer.StrideInBytes = mesh.VertexByteStride;
            triangles.VertexCount = totalVertices - submesh.BaseVertexLocation;
            triangles.VertexFormat = DXGI_FORMAT_R32G32B32_FLOAT;
            triangles.IndexBuffer = mesh.IndexBufferGPU->GetGPUVirtualAddress() + submesh.StartIndexLocation * indexSize;
            triangles.IndexCount = submesh.IndexCount;
            triangles.IndexFormat = mesh.IndexFormat;

            D3D12_BUILD_RAYTRACING_ACCELERATION_STRUCTURE_INPUTS inputs = {};
            inputs.Type = D3D12_RAYTRACING_ACCELERATION_STRUCTURE_TYPE_BOTTOM_LEVEL;
            inputs.DescsLayout = D3D12_ELEMENTS_LAYOUT_ARRAY;
            inputs.Flags = D3D12_RAYTRACING_ACCELERATION_STRUCTURE_BUILD_FLAG_NONE;
            inputs.NumDescs = 1;
            inputs.pGeometryDescs = &geometryDesc;

            D3D12_RAYTRACING_ACCELERATION_STRUCTURE_PREBUILD_INFO info = {};
            d5->GetRaytracingAccelerationStructurePrebuildInfo(&inputs, &info);

            auto blas = std::make_unique<Blas>();
            blas->Result = CreateBufferResources(device.Device(), info.ResultDataMaxSizeInBytes, D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS, D3D12_RESOURCE_STATE_RAYTRACING_ACCELERATION_STRUCTURE);
            auto scratch = CreateBufferResources(device.Device(), info.ScratchDataSizeInBytes, D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS, D3D12_RESOURCE_STATE_UNORDERED_ACCESS);

            D3D12_BUILD_RAYTRACING_ACCELERATION_STRUCTURE_DESC buildDesc = {};
            buildDesc.Inputs = inputs;
            buildDesc.DestAccelerationStructureData = blas->Result->GetGPUVirtualAddress();
            buildDesc.ScratchAccelerationStructureData = scratch->GetGPUVirtualAddress();

            cmdList4->BuildRaytracingAccelerationStructure(&buildDesc, 0, nullptr);

            device.Release().Push(std::move(scratch));

            D3D12_RESOURCE_BARRIER barrier = {};
            barrier.Type = D3D12_RESOURCE_BARRIER_TYPE_UAV;
            barrier.UAV.pResource = blas->Result.Get();

            device.CommandList()->ResourceBarrier(1, &barrier);

            return blas;
        };

	assetManager.ForEachModel([&](ModelHandle, Model& model)
		{
            for (Model::Part& part : model.Parts)
            {
                part.BLAS = _blases.Add(std::move(CreateBlas(*model.Mesh.get(), part.Submesh)));
            }
		});
}

void RayTracing::BuildTlas(GraphicsDevice& device, World& world, AssetManager& assetManager, UploadBuffer<D3D12_RAYTRACING_INSTANCE_DESC>* tlasSB)
{
    std::vector<D3D12_RAYTRACING_INSTANCE_DESC> instances;

    world.ForEachObject([&](MeshHandle, MeshObject& object)
        {
            const Model* model = assetManager.GetModel(object.Model);
            if (!model) { return; }

            for (const Model::Part& part : model->Parts)
            {
                if (!part.BLAS.Valid()) { continue; }

                const Blas* blas = _blases.Get(part.BLAS);
                if (!blas || !blas->Result) { continue; }

                D3D12_RAYTRACING_INSTANCE_DESC desc = {};

                const XMFLOAT4X4& worldMatrix = object.World;

                for (int row = 0; row < 3; ++row)
                {
                    for (int col = 0; col < 4; ++col)
                    {
                        desc.Transform[row][col] = worldMatrix.m[col][row];
                    }
                }

                desc.InstanceID = static_cast<UINT>(instances.size());
                desc.InstanceMask = 0xFF;
                desc.InstanceContributionToHitGroupIndex = 0;
                desc.Flags = D3D12_RAYTRACING_INSTANCE_FLAG_NONE;

                desc.AccelerationStructure = blas->Result->GetGPUVirtualAddress();

                instances.push_back(desc);
            }
        });

    assert(instances.size() <= 10000 && "InstanceDataSB overflow");

    OutputDebugStringA(("RT instances: " + std::to_string(instances.size()) + "\n").c_str());

    for (UINT i = 0; i < instances.size(); ++i)
    {
        tlasSB->CopyData(i, instances[i]);
    }

    BuildTlasAccelerationStructure(device, tlasSB->GpuAddress(), static_cast<UINT>(instances.size()));
}

void RayTracing::DispatchShadows(GraphicsDevice& device, D3D12_GPU_VIRTUAL_ADDRESS passCb, D3D12_GPU_VIRTUAL_ADDRESS rtShadowCb, ID3D12Resource* depth, DescriptorRange depthSrv)
{
    const auto d = _shaderTable->GetDesc();
    assert(d.Width >= 3 * RECORD_STRIDE);

    if (!_tlas.Result) { return; }

    ComPtr<ID3D12GraphicsCommandList4> cl;
    ThrowIfFailed(device.CommandList()->QueryInterface(IID_PPV_ARGS(&cl)));

    auto shadowToUAV = CD3DX12_RESOURCE_BARRIER::Transition(_shadowMask.Get(), D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE, D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
    cl->ResourceBarrier(1, &shadowToUAV);

    auto depthToRead = CD3DX12_RESOURCE_BARRIER::Transition(depth, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE | D3D12_RESOURCE_STATE_DEPTH_READ, D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
    cl->ResourceBarrier(1, &depthToRead);

    cl->SetComputeRootSignature(_rootSignature.Get());
    cl->SetComputeRootShaderResourceView(0, _tlas.Result->GetGPUVirtualAddress());
    cl->SetComputeRootDescriptorTable(1, depthSrv.Gpu());
    cl->SetComputeRootDescriptorTable(2, _shadowSrvUav.Gpu(1));
    cl->SetComputeRootConstantBufferView(3, passCb);
    cl->SetComputeRootConstantBufferView(4, rtShadowCb);

    const D3D12_GPU_VIRTUAL_ADDRESS table = _shaderTable->GetGPUVirtualAddress();

    D3D12_DISPATCH_RAYS_DESC rays = {};
    rays.RayGenerationShaderRecord.StartAddress = table + 0 * RECORD_STRIDE;
    rays.RayGenerationShaderRecord.SizeInBytes = RECORD_STRIDE;
    rays.MissShaderTable.StartAddress = table + 1 * RECORD_STRIDE;
    rays.MissShaderTable.SizeInBytes = RECORD_STRIDE;
    rays.MissShaderTable.StrideInBytes = RECORD_STRIDE;
    rays.HitGroupTable.StartAddress = table + 2 * RECORD_STRIDE;
    rays.HitGroupTable.SizeInBytes = RECORD_STRIDE;
    rays.HitGroupTable.StrideInBytes = RECORD_STRIDE;
    rays.Width = _renderRes.Width;
    rays.Height = _renderRes.Height;
    rays.Depth = 1;

    cl->SetPipelineState1(_rtpso.Get());
    cl->DispatchRays(&rays);

    auto shadowToRead = CD3DX12_RESOURCE_BARRIER::Transition(_shadowMask.Get(), D3D12_RESOURCE_STATE_UNORDERED_ACCESS, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
    cl->ResourceBarrier(1, &shadowToRead);

    auto depthToOut = CD3DX12_RESOURCE_BARRIER::Transition(depth, D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE | D3D12_RESOURCE_STATE_DEPTH_READ);
    cl->ResourceBarrier(1, &depthToOut);
}

ComPtr<ID3D12Resource> RayTracing::CreateBufferResources(ID3D12Device* device, UINT64 size, D3D12_RESOURCE_FLAGS flags, D3D12_RESOURCE_STATES initialState)
{
    D3D12_HEAP_PROPERTIES heapProps = {};
    heapProps.Type = D3D12_HEAP_TYPE_DEFAULT;

    D3D12_RESOURCE_DESC desc = {};
    desc.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
    desc.Alignment = 0;
    desc.Width = size;
    desc.Height = 1;
    desc.DepthOrArraySize = 1;
    desc.MipLevels = 1;
    desc.Format = DXGI_FORMAT_UNKNOWN;
    desc.SampleDesc.Count = 1;
    desc.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
    desc.Flags = flags;

    ComPtr<ID3D12Resource> resource;
    ThrowIfFailed(device->CreateCommittedResource(&heapProps, D3D12_HEAP_FLAG_NONE, &desc, initialState, nullptr, IID_PPV_ARGS(&resource)));

    return resource;
}

void RayTracing::BuildTlasAccelerationStructure(GraphicsDevice& device, D3D12_GPU_VIRTUAL_ADDRESS instanceBufferAddress, UINT instanceCount)
{
    if (_tlas.Result) { device.Release().Push(std::move(_tlas.Result)); }

    if (instanceCount == 0) { return; }

    D3D12_BUILD_RAYTRACING_ACCELERATION_STRUCTURE_INPUTS inputs = {};
    inputs.Type = D3D12_RAYTRACING_ACCELERATION_STRUCTURE_TYPE_TOP_LEVEL;
    inputs.DescsLayout = D3D12_ELEMENTS_LAYOUT_ARRAY;
    inputs.Flags = D3D12_RAYTRACING_ACCELERATION_STRUCTURE_BUILD_FLAG_PREFER_FAST_TRACE;
    inputs.NumDescs = instanceCount;
    inputs.InstanceDescs = instanceBufferAddress;

    ID3D12Device5* d5 = nullptr;
    ThrowIfFailed(device.Device()->QueryInterface(IID_PPV_ARGS(&d5)));

    D3D12_RAYTRACING_ACCELERATION_STRUCTURE_PREBUILD_INFO info = {};
    d5->GetRaytracingAccelerationStructurePrebuildInfo(&inputs, &info);

    _tlas.Result = CreateBufferResources(device.Device(), info.ResultDataMaxSizeInBytes, D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS, D3D12_RESOURCE_STATE_RAYTRACING_ACCELERATION_STRUCTURE);
    auto scratch = CreateBufferResources(device.Device(), info.ScratchDataSizeInBytes, D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS, D3D12_RESOURCE_STATE_UNORDERED_ACCESS);

    D3D12_BUILD_RAYTRACING_ACCELERATION_STRUCTURE_DESC buildDesc = {};

    buildDesc.Inputs = inputs;

    buildDesc.DestAccelerationStructureData = _tlas.Result->GetGPUVirtualAddress();

    buildDesc.ScratchAccelerationStructureData = scratch->GetGPUVirtualAddress();

    ID3D12GraphicsCommandList4* cmdList4 = nullptr;
    ThrowIfFailed(device.CommandList()->QueryInterface(IID_PPV_ARGS(&cmdList4)));
    cmdList4->BuildRaytracingAccelerationStructure(&buildDesc, 0, nullptr);
    cmdList4->Release();

    D3D12_RESOURCE_BARRIER barrier = {};
    barrier.Type = D3D12_RESOURCE_BARRIER_TYPE_UAV;
    barrier.UAV.pResource = _tlas.Result.Get();

    device.CommandList()->ResourceBarrier(1, &barrier);

    device.Release().Push(std::move(scratch));
}

void RayTracing::BuildResources(ID3D12Device* device, Resolution& renderRes)
{
    CD3DX12_HEAP_PROPERTIES heapProp(D3D12_HEAP_TYPE_DEFAULT);

    D3D12_RESOURCE_DESC resDesc = {};
    resDesc.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
    resDesc.Width = renderRes.Width;
    resDesc.Height = renderRes.Height;
    resDesc.DepthOrArraySize = 1;
    resDesc.MipLevels = 1;
    resDesc.Format = DXGI_FORMAT_R8_UNORM;
    resDesc.SampleDesc.Count = 1;
    resDesc.Layout = D3D12_TEXTURE_LAYOUT_UNKNOWN;
    resDesc.Flags = D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS;

    ThrowIfFailed(device->CreateCommittedResource(&heapProp, D3D12_HEAP_FLAG_NONE, &resDesc, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE, nullptr, IID_PPV_ARGS(&_shadowMask)));
}

void RayTracing::BuildViews(ID3D12Device* device)
{
    D3D12_SHADER_RESOURCE_VIEW_DESC srv = {};
    srv.Format = DXGI_FORMAT_R8_UNORM;
    srv.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
    srv.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
    srv.Texture2D.MipLevels = 1;
    device->CreateShaderResourceView(_shadowMask.Get(), &srv, _shadowSrvUav.Cpu(0));

    D3D12_UNORDERED_ACCESS_VIEW_DESC uav = {};
    uav.Format = DXGI_FORMAT_R8_UNORM;
    uav.ViewDimension = D3D12_UAV_DIMENSION_TEXTURE2D;
    device->CreateUnorderedAccessView(_shadowMask.Get(), nullptr, &uav, _shadowSrvUav.Cpu(1));
}

void RayTracing::BuildRootSignature(ID3D12Device* device)
{
    CD3DX12_DESCRIPTOR_RANGE depthRange;
    depthRange.Init(D3D12_DESCRIPTOR_RANGE_TYPE_SRV, 1, 1);   // t1

    CD3DX12_DESCRIPTOR_RANGE maskRange;
    maskRange.Init(D3D12_DESCRIPTOR_RANGE_TYPE_UAV, 1, 0);    // u0

    CD3DX12_ROOT_PARAMETER params[5];
    params[0].InitAsShaderResourceView(0);
    params[1].InitAsDescriptorTable(1, &depthRange);
    params[2].InitAsDescriptorTable(1, &maskRange);
    params[3].InitAsConstantBufferView(0);
    params[4].InitAsConstantBufferView(1);

    CD3DX12_ROOT_SIGNATURE_DESC desc(5, params, 0, nullptr, D3D12_ROOT_SIGNATURE_FLAG_NONE);

    ComPtr<ID3DBlob> serializedRootSig = nullptr;
    ComPtr<ID3DBlob> errorBlob = nullptr;
    HRESULT hr = D3D12SerializeRootSignature(&desc, D3D_ROOT_SIGNATURE_VERSION_1, serializedRootSig.GetAddressOf(), errorBlob.GetAddressOf());

    if (errorBlob != nullptr)
    {
        OutputDebugStringA((char*)errorBlob->GetBufferPointer());
    }

    ThrowIfFailed(hr);
    ThrowIfFailed(device->CreateRootSignature(0, serializedRootSig->GetBufferPointer(), serializedRootSig->GetBufferSize(), IID_PPV_ARGS(&_rootSignature)));
}

void RayTracing::BuildPSO(ID3D12Device* device)
{
    ComPtr<ID3D12Device5> device5;
    ThrowIfFailed(device->QueryInterface(IID_PPV_ARGS(&device5)));

    ComPtr<IDxcBlob> lib = D3DUtil::CompileRtLibrary(LOCAL_PATH_W + L"Shaders/RayTracing/RtShadows.hlsl", LOCAL_PATH_W + L"Shaders");

    CD3DX12_STATE_OBJECT_DESC so(D3D12_STATE_OBJECT_TYPE_RAYTRACING_PIPELINE);

    auto* dxil = so.CreateSubobject<CD3DX12_DXIL_LIBRARY_SUBOBJECT>();
    D3D12_SHADER_BYTECODE bytecode = { lib->GetBufferPointer(), lib->GetBufferSize() };
    dxil->SetDXILLibrary(&bytecode);

    auto* shaderCfg = so.CreateSubobject<CD3DX12_RAYTRACING_SHADER_CONFIG_SUBOBJECT>();
    shaderCfg->Config(sizeof(float), 2 * sizeof(float));

    auto* rs = so.CreateSubobject<CD3DX12_GLOBAL_ROOT_SIGNATURE_SUBOBJECT>();
    rs->SetRootSignature(_rootSignature.Get());

    auto* pipeCfg = so.CreateSubobject<CD3DX12_RAYTRACING_PIPELINE_CONFIG_SUBOBJECT>();
    pipeCfg->Config(1);

    ThrowIfFailed(device5->CreateStateObject(so, IID_PPV_ARGS(&_rtpso)));

    ComPtr<ID3D12StateObjectProperties> props;
    ThrowIfFailed(_rtpso.As(&props));

    D3D12_HEAP_PROPERTIES heap = {};
    heap.Type = D3D12_HEAP_TYPE_UPLOAD;

    D3D12_RESOURCE_DESC bd = {};
    bd.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
    bd.Width = TABLE_SIZE;
    bd.Height = 1;
    bd.DepthOrArraySize = 1;
    bd.MipLevels = 1;
    bd.Format = DXGI_FORMAT_UNKNOWN;
    bd.SampleDesc.Count = 1;
    bd.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;

    ThrowIfFailed(device->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &bd, D3D12_RESOURCE_STATE_GENERIC_READ, nullptr, IID_PPV_ARGS(&_shaderTable)));

    void* rayGenId = props->GetShaderIdentifier(L"ShadowRayGen");
    void* missId = props->GetShaderIdentifier(L"ShadowMiss");
    if (!rayGenId || !missId) { throw std::runtime_error("RT: shader identifier not found"); }

    uint8_t* mapped = nullptr;
    ThrowIfFailed(_shaderTable->Map(0, nullptr, reinterpret_cast<void**>(&mapped)));
    std::memset(mapped, 0, TABLE_SIZE);                                                        // RayGen
    std::memcpy(mapped + 0 * RECORD_STRIDE, rayGenId, D3D12_SHADER_IDENTIFIER_SIZE_IN_BYTES);  // Miss
    std::memcpy(mapped + 1 * RECORD_STRIDE, missId, D3D12_SHADER_IDENTIFIER_SIZE_IN_BYTES);    // HitGroup
    _shaderTable->Unmap(0, nullptr);
}