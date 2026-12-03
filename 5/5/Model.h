#ifndef MODEL_HPP
#define MODEL_HPP

#include <string>
#include <vector>
#include <memory>
#include "SlotHandle.h"
#include "Mesh.h"
#include "Material.h"
#include "BLAS.h"

struct Model
{
    struct Part
    {
        uint32_t Submesh = 0;
        MaterialHandle Material;
        BlasHandle BLAS;
    };

    std::string Name;

    std::unique_ptr<MeshGeometry> Mesh;
    std::vector<Part> Parts;
    std::vector<MaterialHandle> Materials;
};
using ModelHandle = SlotHandle<Model>;

#endif // !MODEL_HPP
