#include "RayTracing.h"
#include <stdexcept>
#include <d3dx12.h>
#include "ThrowIfFaild.h"
#include "UploadBuffer.h"
#include <dxcapi.h>
#include "PathManager.h"

RayTracing::RayTracing(GraphicsDevice& device, Resolution& renderRes) : _renderRes(renderRes)
{
    _maskViews = device.Srv().Allocate(MASK_COUNT * 2);

    BuildResources(device.Device(), renderRes);
    BuildViews(device.Device());

    BuildShadowPipline(device.Device());
    BuildFilterPipeline(device.Device());
}

void RayTracing::OnResize(GraphicsDevice& device, Resolution& renderRes)
{
    for (auto& m : _mask) { device.Release().Push(std::move(m)); }
    _maskViews = device.ReallocateSrv(_maskViews);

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

void RayTracing::UpdateShadowConstant(GraphicsDevice& device, UploadBuffer<RayTracingShadowConstant>& buffer, const LightObject* Sun)
{
    _rtShadowConstant = RayTracingShadowConstant();

    XMVECTOR toLight = XMVectorNegate(XMVector3Normalize(XMLoadFloat3(&Sun->Direction)));
    XMStoreFloat3(&_rtShadowConstant.LightVec, toLight);

    _rtShadowConstant.LightSize = tanf(XMConvertToRadians(Sun->SourceRadius));
    _rtShadowConstant.MaxDist = 1000.0f;
    _rtShadowConstant.TMin = 1e-3f;
    _rtShadowConstant.FrameIndex = device.FrameIndex();
    _rtShadowConstant.RaysPerPixel = 2;
    _rtShadowConstant.MaxFilterRadius = 24.0f;
    _rtShadowConstant.Method = (UINT)RtShadowMethod::Filtered;

    buffer.CopyData(0, _rtShadowConstant);
}

void RayTracing::DispatchShadows(GraphicsDevice& device, D3D12_GPU_VIRTUAL_ADDRESS passCb, D3D12_GPU_VIRTUAL_ADDRESS rtShadowCb, ID3D12Resource* depth, DescriptorRange depthSrv)
{
    const auto d = _shaderTable->GetDesc();
    assert(d.Width >= 3 * RECORD_STRIDE);

    if (!_tlas.Result) { return; }

    ComPtr<ID3D12GraphicsCommandList4> cl;
    ThrowIfFailed(device.CommandList()->QueryInterface(IID_PPV_ARGS(&cl)));

    auto Tr = [&](ID3D12Resource* r, D3D12_RESOURCE_STATES from, D3D12_RESOURCE_STATES to)
        {
            auto b = CD3DX12_RESOURCE_BARRIER::Transition(r, from, to);
            cl->ResourceBarrier(1, &b);
        };

    const auto UAV = D3D12_RESOURCE_STATE_UNORDERED_ACCESS;

    Tr(_mask[MASK_RAW].Get(), MASK_SRV_STATE, UAV);
    Tr(depth, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE | D3D12_RESOURCE_STATE_DEPTH_READ, D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);

    cl->SetComputeRootSignature(_shadowRootSignature.Get());
    cl->SetComputeRootShaderResourceView(0, _tlas.Result->GetGPUVirtualAddress());
    cl->SetComputeRootDescriptorTable(1, depthSrv.Gpu());
    cl->SetComputeRootDescriptorTable(2, _maskViews.Gpu(MaskUavIdx(MASK_RAW)));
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

    cl->SetPipelineState1(_shadowRtPso.Get());
    cl->DispatchRays(&rays);

    Tr(_mask[MASK_RAW].Get(), UAV, MASK_SRV_STATE);

    if (_rtShadowConstant.Method == static_cast<UINT>(RtShadowMethod::Filtered))
    {
        struct FilterConstants
        {
            float LightSize;
            float MaxRadius;
            float DepthTol;
            int   Dilate;
            UINT  Width, Height;
            UINT  pad[2];
        } fc = {};

        fc.LightSize = _rtShadowConstant.LightSize;
        fc.MaxRadius = _rtShadowConstant.MaxFilterRadius;
        fc.DepthTol = 0.02f;
        fc.Dilate = 16;
        fc.Width = _renderRes.Width;
        fc.Height = _renderRes.Height;

        cl->SetComputeRootSignature(_filterRootSig.Get());
        cl->SetComputeRootConstantBufferView(0, passCb);
        cl->SetComputeRoot32BitConstants(1, 8, &fc, 0);
        cl->SetComputeRootDescriptorTable(3, depthSrv.Gpu());

        const UINT gx = (_renderRes.Width + 7) / 8;
        const UINT gy = (_renderRes.Height + 7) / 8;

        auto Pass = [&](int pso, MaskId in, MaskId out)
            {
                Tr(_mask[out].Get(), MASK_SRV_STATE, UAV);
                cl->SetPipelineState(_filterPso[pso].Get());
                cl->SetComputeRootDescriptorTable(2, _maskViews.Gpu(MaskSrvIdx(in)));
                cl->SetComputeRootDescriptorTable(4, _maskViews.Gpu(MaskUavIdx(out)));
                cl->Dispatch(gx, gy, 1);
                Tr(_mask[out].Get(), UAV, MASK_SRV_STATE);
            };

        Pass(0, MASK_RAW, MASK_A); // DilateH
        Pass(1, MASK_A, MASK_B);   // DilateV
        Pass(2, MASK_B, MASK_A);   // BlurH
        Pass(3, MASK_A, MASK_RAW); // BlurV
    }

    Tr(depth, D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE | D3D12_RESOURCE_STATE_DEPTH_READ);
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
    resDesc.Format = DXGI_FORMAT_R16G16_FLOAT;
    resDesc.SampleDesc.Count = 1;
    resDesc.Layout = D3D12_TEXTURE_LAYOUT_UNKNOWN;
    resDesc.Flags = D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS;

    for (auto& m : _mask)
    {
        ThrowIfFailed(device->CreateCommittedResource(&heapProp, D3D12_HEAP_FLAG_NONE, &resDesc, MASK_SRV_STATE, nullptr, IID_PPV_ARGS(&m)));
    }
}

void RayTracing::BuildViews(ID3D12Device* device)
{
    D3D12_SHADER_RESOURCE_VIEW_DESC srv = {};
    srv.Format = DXGI_FORMAT_R16G16_FLOAT;
    srv.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
    srv.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
    srv.Texture2D.MipLevels = 1;

    D3D12_UNORDERED_ACCESS_VIEW_DESC uav = {};
    uav.Format = DXGI_FORMAT_R16G16_FLOAT;
    uav.ViewDimension = D3D12_UAV_DIMENSION_TEXTURE2D;

    for (UINT i = 0; i < MASK_COUNT; ++i)
    {
        device->CreateShaderResourceView(_mask[i].Get(), &srv, _maskViews.Cpu(MaskSrvIdx(i)));
        device->CreateUnorderedAccessView(_mask[i].Get(), nullptr, &uav, _maskViews.Cpu(MaskUavIdx(i)));
    }
}

void RayTracing::BuildShadowPipline(ID3D12Device* device)
{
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
        ThrowIfFailed(device->CreateRootSignature(0, serializedRootSig->GetBufferPointer(), serializedRootSig->GetBufferSize(), IID_PPV_ARGS(&_shadowRootSignature)));
    }

    {
        ComPtr<ID3D12Device5> device5;
        ThrowIfFailed(device->QueryInterface(IID_PPV_ARGS(&device5)));

        ComPtr<IDxcBlob> lib = D3DUtil::CompileRtLibrary(LOCAL_PATH_W + L"Shaders/RayTracing/RtShadows.hlsl", LOCAL_PATH_W + L"Shaders");

        CD3DX12_STATE_OBJECT_DESC so(D3D12_STATE_OBJECT_TYPE_RAYTRACING_PIPELINE);

        auto* dxil = so.CreateSubobject<CD3DX12_DXIL_LIBRARY_SUBOBJECT>();
        D3D12_SHADER_BYTECODE bytecode = { lib->GetBufferPointer(), lib->GetBufferSize() };
        dxil->SetDXILLibrary(&bytecode);

        auto* shaderCfg = so.CreateSubobject<CD3DX12_RAYTRACING_SHADER_CONFIG_SUBOBJECT>();
        shaderCfg->Config(2 * sizeof(float), 2 * sizeof(float));

        auto* rs = so.CreateSubobject<CD3DX12_GLOBAL_ROOT_SIGNATURE_SUBOBJECT>();
        rs->SetRootSignature(_shadowRootSignature.Get());

        auto* pipeCfg = so.CreateSubobject<CD3DX12_RAYTRACING_PIPELINE_CONFIG_SUBOBJECT>();
        pipeCfg->Config(1);

        auto* hitGroup = so.CreateSubobject<CD3DX12_HIT_GROUP_SUBOBJECT>();
        hitGroup->SetClosestHitShaderImport(L"ShadowHit");
        hitGroup->SetHitGroupExport(L"ShadowHitGroup");
        hitGroup->SetHitGroupType(D3D12_HIT_GROUP_TYPE_TRIANGLES);

        ThrowIfFailed(device5->CreateStateObject(so, IID_PPV_ARGS(&_shadowRtPso)));

        ComPtr<ID3D12StateObjectProperties> props;
        ThrowIfFailed(_shadowRtPso.As(&props));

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
        void* hitId = props->GetShaderIdentifier(L"ShadowHitGroup");
        if (!rayGenId || !missId || !hitId) { throw std::runtime_error("RT: shader identifier not found"); }

        uint8_t* mapped = nullptr;
        ThrowIfFailed(_shaderTable->Map(0, nullptr, reinterpret_cast<void**>(&mapped)));
        std::memset(mapped, 0, TABLE_SIZE);
        std::memcpy(mapped + 0 * RECORD_STRIDE, rayGenId, D3D12_SHADER_IDENTIFIER_SIZE_IN_BYTES);  // RayGen
        std::memcpy(mapped + 1 * RECORD_STRIDE, missId, D3D12_SHADER_IDENTIFIER_SIZE_IN_BYTES);  // Miss
        std::memcpy(mapped + 2 * RECORD_STRIDE, hitId, D3D12_SHADER_IDENTIFIER_SIZE_IN_BYTES);  // HitGroup
        _shaderTable->Unmap(0, nullptr);
    }
}

void RayTracing::BuildFilterPipeline(ID3D12Device* device)
{
    {
        CD3DX12_DESCRIPTOR_RANGE inRange;
        inRange.Init(D3D12_DESCRIPTOR_RANGE_TYPE_SRV, 1, 0);  // t0

        CD3DX12_DESCRIPTOR_RANGE depthRange;
        depthRange.Init(D3D12_DESCRIPTOR_RANGE_TYPE_SRV, 1, 1); // t1

        CD3DX12_DESCRIPTOR_RANGE outRange;
        outRange.Init(D3D12_DESCRIPTOR_RANGE_TYPE_UAV, 1, 0);  // u0

        CD3DX12_ROOT_PARAMETER params[5];
        params[0].InitAsConstantBufferView(0);          // pass CB (b0)
        params[1].InitAsConstants(8, 1);                // b1: FilterConstants
        params[2].InitAsDescriptorTable(1, &inRange);
        params[3].InitAsDescriptorTable(1, &depthRange);
        params[4].InitAsDescriptorTable(1, &outRange);

        CD3DX12_ROOT_SIGNATURE_DESC desc(5, params, 0, nullptr, D3D12_ROOT_SIGNATURE_FLAG_NONE);

        ComPtr<ID3DBlob> serializedRootSig = nullptr;
        ComPtr<ID3DBlob> errorBlob = nullptr;
        HRESULT hr = D3D12SerializeRootSignature(&desc, D3D_ROOT_SIGNATURE_VERSION_1, serializedRootSig.GetAddressOf(), errorBlob.GetAddressOf());

        if (errorBlob != nullptr)
        {
            OutputDebugStringA((char*)errorBlob->GetBufferPointer());
        }

        ThrowIfFailed(hr);
        ThrowIfFailed(device->CreateRootSignature(0, serializedRootSig->GetBufferPointer(), serializedRootSig->GetBufferSize(), IID_PPV_ARGS(&_filterRootSig)));
    }

    {
        static const char* entries[4] = { "DilateH", "DilateV", "BlurH", "BlurV" };
        for (int i = 0; i < 4; ++i)
        {
            ComPtr<ID3DBlob> cs = D3DUtil::CompileShader(LOCAL_PATH_W + L"Shaders/RayTracing/RtShadowFilter.hlsl", nullptr, entries[i], "cs_5_1");

            D3D12_COMPUTE_PIPELINE_STATE_DESC pso = {};
            pso.pRootSignature = _filterRootSig.Get();
            pso.CS = { cs->GetBufferPointer(), cs->GetBufferSize() };
            ThrowIfFailed(device->CreateComputePipelineState(&pso, IID_PPV_ARGS(&_filterPso[i])));
        }
    }
}
