#ifndef I_MODEL_PARSER_MODULE_HPP
#define I_MODEL_PARSER_MODULE_HPP

#include "ModelParserStructs.h"

class IModelParserModule
{
public:
    virtual ~IModelParserModule() = default;

    virtual bool SupportsFormat(const std::string& format) const = 0;

    virtual const char* Name() const = 0;

    virtual bool Load(const std::string& path, MeshInfo& outMesh) = 0;
};

#endif // !I_MODEL_PARSER_MODULE_HPP
