#ifndef MODEL_PARSE_HPP
#define MODEL_PARSE_HPP

#include <memory>

#include "ModelParserStructs.h"
#include "IModelParserModule.h"

#include "GraphicsDevice.h"

class ModelParser
{
public:
    static bool LoadMesh(const std::string& path, MeshInfo& outMesh);

    static void RegisterModule(std::unique_ptr<IModelParserModule> module);

private:
    static IModelParserModule* SelectModule(const std::string& format);
    static std::string ExtractFormat(const std::string& path);

    static std::vector<std::unique_ptr<IModelParserModule>>& Modules();
};

namespace MeshletBuilder
{
	constexpr UINT MAX_VERTS = 64, MAX_PRIMS = 128;

	MeshletBuffers Build(GraphicsDevice& device, const MeshInfo& info, MeshGeometry& geo);
}

#endif // !MODEL_PARSE_HPP
