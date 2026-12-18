#ifndef MODEL_PARSER_STRUCTS_HPP
#define MODEL_PARSER_STRUCTS_HPP

#include <string>
#include <vector>
#include <unordered_map>
#include <DirectXMath.h>
#include <DirectXCollision.h>

#include "MathHelper.h"
#include "Mesh.h"

using uint16 = std::uint16_t;
using uint32 = std::uint32_t;

struct SubmeshInfo
{
	std::string Name;
	std::string MaterialName;
	DirectX::BoundingBox Bounds;

	UINT VertexOffset = 0;
	UINT VertexCount = 0;

	UINT IndexOffset = 0;
	UINT IndexCount = 0;
};

struct MaterialInfo
{
	std::string Name;

	std::string DiffuseTextureName;
	std::string NormalTextureName;
	std::string MetallicTextureName;
	std::string RoughnessTextureName;
	std::string AOTextureName;
	std::string DisplacementTextureName;

	DirectX::XMFLOAT4 DiffuseColor = { 1, 1, 1, 1 };
	float Roughness = 0.5f;
	float Metallic = 0.0f;

	DirectX::XMFLOAT4X4 MatTransform = MathHelper::Identity4x4();
};

struct MeshInfo
{
	std::string MeshName;
	std::vector<Vertex> Vertices;
	std::vector<uint32_t> Indices32;

	std::vector<SubmeshInfo> Submeshes;
	std::unordered_map<std::string, MaterialInfo> Materials;
};

#endif // !MODEL_PARSER_STRUCTS_HPP
