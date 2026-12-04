#ifndef NO_SHADOW_HPP
#define NO_SHADOW_HPP

#include "ShadowTechnique.h"

class NoShadow : public ShadowTechnique
{
public:
    explicit NoShadow(GraphicsDevice& device)
    {
        _table = device.Srv().Allocate(2);
        ShadowSrv::NullCascade(device.Device(), _table.Cpu(0));
        ShadowSrv::NullMask(device.Device(), _table.Cpu(1));
    }

    ShadowMode GetMode() const override { return ShadowMode::None; }
    ShadowStage Stage() const override { return ShadowStage::AfterGeometry; }
    DescriptorRange LightingTable() const override { return _table; }

private:
    DescriptorRange _table;
};

#endif // !NO_SHADOW_HPP
