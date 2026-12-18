#include "ModelParser.h"

#include <filesystem>
#include <iostream>

#include <DirectXMesh.h>

#include "GraphicsDevice.h"
#include "D3DUtil.h"
#include "ThrowIfFaild.h"

using namespace DirectX;

namespace
{
    template<typename T>
    ComPtr<ID3D12Resource> Upload(GraphicsDevice& device, const std::vector<T>& data)
    {
        ComPtr<ID3D12Resource> upload;
        ComPtr<ID3D12Resource> gpu = D3DUtil::CreateDefaultBuffer(device.Device(), device.CommandList(), data.data(), (UINT)(data.size() * sizeof(T)), upload);

        device.Release().Push(upload);
        return gpu;
    }

    void CreateStructuredSrv(GraphicsDevice& device, ID3D12Resource* res, UINT count, UINT stride, D3D12_CPU_DESCRIPTOR_HANDLE h)
    {
        D3D12_SHADER_RESOURCE_VIEW_DESC d = {};
        d.ViewDimension = D3D12_SRV_DIMENSION_BUFFER;
        d.Format = DXGI_FORMAT_UNKNOWN;
        d.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
        d.Buffer.FirstElement = 0;
        d.Buffer.NumElements = count;
        d.Buffer.StructureByteStride = stride;
        device.Device()->CreateShaderResourceView(res, &d, h);
    }
}

MeshletBuffers MeshletBuilder::Build(GraphicsDevice& device, const MeshInfo& info, MeshGeometry& geo)
{
    std::vector<DirectX::Meshlet> meshlets;
    std::vector<uint32_t> uniqueVertexIB;
    std::vector<DirectX::MeshletTriangle> prims;
    std::vector<DirectX::CullData> cull;

    std::vector<XMFLOAT3> positions;

    for (size_t i = 0; i < info.Submeshes.size(); ++i)
    {
        const SubmeshInfo& sm = info.Submeshes[i];

        if (sm.IndexCount == 0 || sm.VertexCount == 0)
        {
            geo.Submeshes[i].MeshletOffset = (UINT)meshlets.size();
            geo.Submeshes[i].MeshletCount = 0;
            continue;
        }

        positions.clear();
        positions.reserve(sm.VertexCount);
        for (UINT v = 0; v < sm.VertexCount; ++v)
        {
            positions.push_back(info.Vertices[sm.VertexOffset + v].Pos);
        }

        const uint32_t* indices = &info.Indices32[sm.IndexOffset];
        const size_t faceCount = sm.IndexCount / 3;

        std::vector<DirectX::Meshlet> m;
        std::vector<uint8_t> uvb;
        std::vector<DirectX::MeshletTriangle> p;
        std::vector<DirectX::CullData> c;

        ThrowIfFailed(DirectX::ComputeMeshlets(indices, faceCount, positions.data(), positions.size(), nullptr, m, uvb, p, MAX_VERTS, MAX_PRIMS));

        const uint32_t* uvb32 = reinterpret_cast<const uint32_t*>(uvb.data());
        const size_t uvb32Count = uvb.size() / sizeof(uint32_t);

        c.resize(m.size());
        ThrowIfFailed(DirectX::ComputeCullData(positions.data(), positions.size(), m.data(), m.size(), uvb32, uvb32Count, p.data(), p.size(), c.data()));

        const UINT vertBase = (UINT)uniqueVertexIB.size();
        const UINT primBase = (UINT)prims.size();
        for (auto& x : m) { x.VertOffset += vertBase; x.PrimOffset += primBase; }

        geo.Submeshes[i].MeshletOffset = (UINT)meshlets.size();
        geo.Submeshes[i].MeshletCount = (UINT)m.size();

        meshlets.insert(meshlets.end(), m.begin(), m.end());
        uniqueVertexIB.insert(uniqueVertexIB.end(), uvb32, uvb32 + uvb32Count);
        prims.insert(prims.end(), p.begin(), p.end());
        cull.insert(cull.end(), c.begin(), c.end());
    }

    MeshletBuffers out;
    out.Meshlets = Upload(device, meshlets);
    out.UniqueVertexIB = Upload(device, uniqueVertexIB);
    out.PrimitiveIB = Upload(device, prims);
    out.CullData = Upload(device, cull);

    out.Srv = device.Srv().Allocate(5);
    CreateStructuredSrv(device, out.Meshlets.Get(), (UINT)meshlets.size(), sizeof(DirectX::Meshlet), out.Srv.Cpu(0));
    CreateStructuredSrv(device, out.UniqueVertexIB.Get(), (UINT)uniqueVertexIB.size(), sizeof(uint32_t), out.Srv.Cpu(1));
    CreateStructuredSrv(device, out.PrimitiveIB.Get(), (UINT)prims.size(), sizeof(DirectX::MeshletTriangle), out.Srv.Cpu(2));
    CreateStructuredSrv(device, out.CullData.Get(), (UINT)cull.size(), sizeof(DirectX::CullData), out.Srv.Cpu(3));
    CreateStructuredSrv(device, geo.VertexBufferGPU.Get(), geo.VertexBufferByteSize / geo.VertexByteStride, geo.VertexByteStride, out.Srv.Cpu(4));

    return out;
}


std::vector<std::unique_ptr<IModelParserModule>>& ModelParser::Modules()
{
    static std::vector<std::unique_ptr<IModelParserModule>> modules;
    return modules;
}

void ModelParser::RegisterModule(std::unique_ptr<IModelParserModule> module)
{
    if (!module) { return; }
    std::cout << "[ModelParser] Registered module: " << module->Name() << "\n";
    Modules().push_back(std::move(module));
}

std::string ModelParser::ExtractFormat(const std::string& path)
{
    std::string ext = std::filesystem::path(path).extension().string();
    if (!ext.empty() && ext[0] == '.') { ext.erase(0, 1); }
    std::transform(ext.begin(), ext.end(), ext.begin(), [](unsigned char c) { return (char)std::tolower(c); });
    return ext;
}

IModelParserModule* ModelParser::SelectModule(const std::string& format)
{
    for (auto& m : Modules())
    {
        if (m->SupportsFormat(format)) { return m.get(); }
    }

    return nullptr;
}

bool ModelParser::LoadMesh(const std::string& path, MeshInfo& outMesh)
{
    outMesh = MeshInfo();

    std::cout << "[ModelParser] Loading mesh: " << path << "\n";

    if (!std::filesystem::exists(path))
    {
        std::cerr << "[ModelParser] ERROR: file not found: " << path << "\n";
        return false;
    }

    const std::string format = ExtractFormat(path);
    if (format.empty())
    {
        std::cerr << "[ModelParser] ERROR: no file extension: " << path << "\n";
        return false;
    }
    std::cout << "[ModelParser] Detected format: " << format << "\n";

    IModelParserModule* module = SelectModule(format);
    if (!module)
    {
        std::cerr << "[ModelParser] ERROR: no module for format '" << format << "'\n";
        return false;
    }
    std::cout << "[ModelParser] Using module: " << module->Name() << "\n";

    if (!module->Load(path, outMesh))
    {
        std::cerr << "[ModelParser] ERROR: module '" << module->Name() << "' failed to load: " << path << "\n";
        outMesh = MeshInfo();
        return false;
    }

    std::cout << "[ModelParser] Loaded OK: " << path << "\n";
    return true;
}
