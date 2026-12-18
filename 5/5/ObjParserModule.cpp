#include "ObjParserModule.h"

#include <filesystem>
#include <iostream>
#include "rapidobj/rapidobj.hpp"

#include <algorithm>
#include <cmath>
#include <map>

using namespace DirectX;

namespace
{
    struct IndexKey
    {
        int32_t p, t, n;
        bool operator==(const IndexKey& o) const { return p == o.p && t == o.t && n == o.n; }
    };

    struct IndexKeyHash
    {
        size_t operator()(const IndexKey& k) const noexcept
        {
            size_t h = (size_t)(uint32_t)k.p;
            h = h * 1000003u ^ (size_t)(uint32_t)k.t;
            h = h * 1000003u ^ (size_t)(uint32_t)k.n;
            return h;
        }
    };

    std::string TexName(const std::string& s)
    {
        if (s.empty()) { return ""; }
        std::string name;
        try { name = std::filesystem::path(s).filename().string(); }
        catch (...) { name = s; }
        std::transform(name.begin(), name.end(), name.begin(), [](unsigned char c) { return (char)std::tolower(c); });
        return name;
    }

    MaterialInfo ConvertMaterial(const rapidobj::Material& m, const std::string& name)
    {
        MaterialInfo mi{};
        mi.Name = name;

        mi.DiffuseColor = XMFLOAT4(m.diffuse[0], m.diffuse[1], m.diffuse[2], 1.0f);

        if (m.roughness > 0.0f)
        {
            mi.Roughness = std::min(m.roughness, 1.0f);
        }
        else if (m.shininess > 0.0f)
        {
            float normalized = std::min(m.shininess / 1000.0f, 1.0f);
            mi.Roughness = 1.0f - sqrtf(normalized);
        }
        mi.Metallic = std::clamp(m.metallic, 0.0f, 1.0f);

        mi.DiffuseTextureName = TexName(m.diffuse_texname);
        mi.NormalTextureName = TexName(!m.normal_texname.empty() ? m.normal_texname : m.bump_texname);
        mi.MetallicTextureName = TexName(m.metallic_texname);
        mi.RoughnessTextureName = TexName(m.roughness_texname);
        mi.DisplacementTextureName = TexName(m.displacement_texname);

        return mi;
    }

    void BuildSubmesh(const rapidobj::Result& result,
        const rapidobj::Mesh& mesh,
        const std::vector<uint32_t>& faces,
        const std::string& subName,
        const std::string& materialName,
        MeshInfo& out)
    {
        const auto& pos = result.attributes.positions;
        const auto& tex = result.attributes.texcoords;
        const auto& nor = result.attributes.normals;

        const uint32_t vertexOffset = (uint32_t)out.Vertices.size();
        const uint32_t indexOffset = (uint32_t)out.Indices32.size();

        std::unordered_map<IndexKey, uint32_t, IndexKeyHash> remap;
        remap.reserve(faces.size() * 3);

        std::vector<char> needsNormal;
        std::vector<uint32_t> localIndices;
        localIndices.reserve(faces.size() * 3);

        for (uint32_t f : faces)
        {
            for (int c = 0; c < 3; ++c)
            {
                const rapidobj::Index& idx = mesh.indices[f * 3 + c];
                IndexKey key{ idx.position_index, idx.texcoord_index, idx.normal_index };

                auto it = remap.find(key);
                if (it != remap.end())
                {
                    localIndices.push_back(it->second);
                    continue;
                }

                Vertex v{};
                v.Pos = { pos[idx.position_index * 3 + 0],
                          pos[idx.position_index * 3 + 1],
                          pos[idx.position_index * 3 + 2] };

                if (idx.normal_index >= 0)
                {
                    v.Normal = { nor[idx.normal_index * 3 + 0],
                                 nor[idx.normal_index * 3 + 1],
                                 nor[idx.normal_index * 3 + 2] };
                }
                else { v.Normal = { 0, 0, 0 }; }

                if (idx.texcoord_index >= 0)
                {
                    v.TexC = { tex[idx.texcoord_index * 2 + 0],
                               1.0f - tex[idx.texcoord_index * 2 + 1] };
                }
                else { v.TexC = { 0, 0 }; }

                v.Tangent = { 1, 0, 0, 1 };

                uint32_t newIndex = (uint32_t)out.Vertices.size() - vertexOffset;
                out.Vertices.push_back(v);
                needsNormal.push_back(idx.normal_index < 0 ? 1 : 0);
                remap.emplace(key, newIndex);
                localIndices.push_back(newIndex);
            }
        }

        const uint32_t vertexCount = (uint32_t)out.Vertices.size() - vertexOffset;
        Vertex* verts = out.Vertices.data() + vertexOffset;

        bool anyGenerated = false;
        for (uint32_t i = 0; i + 2 < localIndices.size(); i += 3)
        {
            uint32_t i0 = localIndices[i], i1 = localIndices[i + 1], i2 = localIndices[i + 2];
            XMVECTOR p0 = XMLoadFloat3(&verts[i0].Pos);
            XMVECTOR p1 = XMLoadFloat3(&verts[i1].Pos);
            XMVECTOR p2 = XMLoadFloat3(&verts[i2].Pos);
            XMVECTOR fn = XMVector3Cross(XMVectorSubtract(p1, p0), XMVectorSubtract(p2, p0));

            for (uint32_t vi : { i0, i1, i2 })
            {
                if (!needsNormal[vi]) { continue; }
                XMVECTOR n = XMVectorAdd(XMLoadFloat3(&verts[vi].Normal), fn);
                XMStoreFloat3(&verts[vi].Normal, n);
                anyGenerated = true;
            }
        }
        if (anyGenerated)
        {
            for (uint32_t i = 0; i < vertexCount; ++i)
            {
                if (!needsNormal[i]) { continue; }
                XMVECTOR n = XMVector3Normalize(XMLoadFloat3(&verts[i].Normal));
                if (XMVector3Equal(n, XMVectorZero())) { n = XMVectorSet(0, 1, 0, 0); }
                XMStoreFloat3(&verts[i].Normal, n);
            }
        }

        std::vector<XMFLOAT3> tan1(vertexCount, XMFLOAT3(0, 0, 0));
        std::vector<XMFLOAT3> tan2(vertexCount, XMFLOAT3(0, 0, 0));

        for (uint32_t i = 0; i + 2 < localIndices.size(); i += 3)
        {
            uint32_t i0 = localIndices[i], i1 = localIndices[i + 1], i2 = localIndices[i + 2];

            XMVECTOR p0 = XMLoadFloat3(&verts[i0].Pos);
            XMVECTOR e1 = XMVectorSubtract(XMLoadFloat3(&verts[i1].Pos), p0);
            XMVECTOR e2 = XMVectorSubtract(XMLoadFloat3(&verts[i2].Pos), p0);

            float du1 = verts[i1].TexC.x - verts[i0].TexC.x;
            float dv1 = verts[i1].TexC.y - verts[i0].TexC.y;
            float du2 = verts[i2].TexC.x - verts[i0].TexC.x;
            float dv2 = verts[i2].TexC.y - verts[i0].TexC.y;

            float det = du1 * dv2 - du2 * dv1;
            if (fabsf(det) < 1e-12f) { continue; }
            float r = 1.0f / det;

            XMVECTOR t = XMVectorScale(XMVectorSubtract(XMVectorScale(e1, dv2), XMVectorScale(e2, dv1)), r);
            XMVECTOR b = XMVectorScale(XMVectorSubtract(XMVectorScale(e2, du1), XMVectorScale(e1, du2)), r);

            for (uint32_t vi : { i0, i1, i2 })
            {
                XMStoreFloat3(&tan1[vi], XMVectorAdd(XMLoadFloat3(&tan1[vi]), t));
                XMStoreFloat3(&tan2[vi], XMVectorAdd(XMLoadFloat3(&tan2[vi]), b));
            }
        }

        for (uint32_t i = 0; i < vertexCount; ++i)
        {
            XMVECTOR n = XMLoadFloat3(&verts[i].Normal);
            XMVECTOR t = XMLoadFloat3(&tan1[i]);
            XMVECTOR b = XMLoadFloat3(&tan2[i]);

            t = XMVectorSubtract(t, XMVectorMultiply(n, XMVector3Dot(n, t)));

            if (XMVector3LengthSq(t).m128_f32[0] < 1e-12f)
            {
                XMVECTOR axis = (fabsf(verts[i].Normal.x) > 0.9f) ? XMVectorSet(0, 1, 0, 0) : XMVectorSet(1, 0, 0, 0);
                t = XMVector3Cross(axis, n);
            }
            t = XMVector3Normalize(t);

            float w = (XMVectorGetX(XMVector3Dot(XMVector3Cross(n, t), b)) < 0.0f) ? -1.0f : 1.0f;
            XMFLOAT3 tf; XMStoreFloat3(&tf, t);
            verts[i].Tangent = { tf.x, tf.y, tf.z, w };
        }

        out.Indices32.insert(out.Indices32.end(), localIndices.begin(), localIndices.end());

        SubmeshInfo sub;
        sub.Name = subName;
        sub.MaterialName = materialName;
        sub.VertexOffset = vertexOffset;
        sub.VertexCount = vertexCount;
        sub.IndexOffset = indexOffset;
        sub.IndexCount = (uint32_t)localIndices.size();
        if (vertexCount > 0)
        {
            BoundingBox::CreateFromPoints(sub.Bounds, vertexCount, &verts[0].Pos, sizeof(Vertex));
        }
        out.Submeshes.push_back(sub);
    }
}

bool ObjParserModule::Load(const std::string& path, MeshInfo& out)
{
    out = MeshInfo();
    out.MeshName = std::filesystem::path(path).stem().string();

    std::cout << "[ObjParser] Parsing: " << path << "\n";

    rapidobj::Result result = rapidobj::ParseFile(path, rapidobj::MaterialLibrary::Default(rapidobj::Load::Optional));

    if (result.error)
    {
        std::cerr << "[ObjParser] ERROR: " << result.error.code.message() << " (line " << result.error.line_num << "): " << result.error.line << "\n";
        return false;
    }

    if (!rapidobj::Triangulate(result))
    {
        std::cerr << "[ObjParser] ERROR: triangulation failed: " << path << "\n";
        return false;
    }

    if (result.attributes.positions.empty() || result.shapes.empty())
    {
        std::cerr << "[ObjParser] ERROR: file has no geometry: " << path << "\n";
        return false;
    }

    std::vector<std::string> matNames(result.materials.size());
    for (size_t i = 0; i < result.materials.size(); ++i)
    {
        matNames[i] = result.materials[i].name.empty() ? "material_" + std::to_string(i) : result.materials[i].name;
    }

    const std::string defaultMat = "default";

    for (const rapidobj::Shape& shape : result.shapes)
    {
        const rapidobj::Mesh& mesh = shape.mesh;
        const size_t faceCount = mesh.num_face_vertices.size();
        if (faceCount == 0) { continue; }

        std::map<int, std::vector<uint32_t>> facesByMat;
        for (uint32_t f = 0; f < faceCount; ++f)
        {
            int mid = mesh.material_ids.empty() ? -1 : mesh.material_ids[f];
            if (mid >= (int)matNames.size()) { mid = -1; }
            facesByMat[mid].push_back(f);
        }

        for (auto& [mid, faces] : facesByMat)
        {
            std::string matName = (mid >= 0) ? matNames[mid] : defaultMat;

            if (out.Materials.count(matName) == 0)
            {
                if (mid >= 0) { out.Materials[matName] = ConvertMaterial(result.materials[mid], matName); }
                else
                {
                    MaterialInfo mi{};
                    mi.Name = defaultMat;
                    out.Materials[defaultMat] = mi;
                }
            }

            std::string subName = shape.name.empty() ? "submesh_" + std::to_string(out.Submeshes.size()) : shape.name;
            if (facesByMat.size() > 1) { subName += "_" + matName; }

            BuildSubmesh(result, mesh, faces, subName, matName, out);
        }
    }

    std::cout << "[ObjParser] Loaded: " << out.Vertices.size() << " vertices, "
        << out.Indices32.size() / 3 << " triangles, "
        << out.Submeshes.size() << " submeshes, "
        << out.Materials.size() << " materials\n";

    return !out.Submeshes.empty();
}