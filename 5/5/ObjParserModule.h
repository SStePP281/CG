#ifndef OBJ_PARSER_MODULE_HPP
#define OBJ_PARSER_MODULE_HPP

#include "IModelParserModule.h"

class ObjParserModule : public IModelParserModule
{
public:
    bool SupportsFormat(const std::string& f) const override { return f == "obj"; }
    const char* Name() const override { return "rapidobj"; }

    bool Load(const std::string& path, MeshInfo& out) override;
};

#endif // !OBJ_PARSER_MODULE_HPP
