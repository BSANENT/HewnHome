#include "presentation.h"

#include "catalog.h"

#include <QObject>

namespace hewn {

const std::vector<FinishOption> &presetLooks()
{
    using S = SidingKind;
    using R = RoofingKind;
    static const std::vector<FinishOption> looks = {
        {QObject::tr("Modern farmhouse"), S::BoardAndBatten, 0xf4f2ec, R::StandingSeamMetal, 0x2b2b2d, 0x26262a},
        {QObject::tr("Classic grey"), S::FiberCementLap, 0xa9aba7, R::AsphaltShingle, 0x3c3c3e, 0xf7f4ee},
        {QObject::tr("Craftsman"), S::CedarShingle, 0x7d8466, R::AsphaltShingle, 0x5a4a3c, 0xe9e1cc},
        {QObject::tr("Coastal"), S::FiberCementLap, 0xb9cdd6, R::AsphaltShingle, 0x6e6e6e, 0xffffff},
        {QObject::tr("Mountain"), S::BoardAndBatten, 0x6b5440, R::StandingSeamMetal, 0x3f4a3c, 0x2e2a26},
        {QObject::tr("Desert stucco"), S::Stucco, 0xd8c3a0, R::ConcreteTile, 0xa45a3c, 0x7a5a40},
        {QObject::tr("Traditional brick"), S::Brick, 0x9a4f3a, R::AsphaltShingle, 0x3a3634, 0xf2eee4},
        {QObject::tr("Navy and white"), S::FiberCementLap, 0x2f3d55, R::AsphaltShingle, 0x3b3b3d, 0xffffff},
    };
    return looks;
}

FinishOption currentLook(const ExteriorFinish &f, const QString &name)
{
    return {name, f.siding, f.sidingColor, f.roofing, f.roofColor, f.trimColor};
}

void applyLook(ExteriorFinish &f, const FinishOption &look)
{
    if (const CatalogProduct *p = sidingProduct(f); !p || p->siding != look.siding)
        f.sidingProduct.clear();
    if (const CatalogProduct *p = roofProduct(f); !p || p->roofing != look.roofing)
        f.roofProduct.clear();
    f.siding = look.siding;
    f.sidingColor = look.sidingColor;
    f.roofing = look.roofing;
    f.roofColor = look.roofColor;
    f.trimColor = look.trimColor;
}

bool sameLook(const ExteriorFinish &f, const FinishOption &look)
{
    return f.siding == look.siding && f.sidingColor == look.sidingColor && f.roofing == look.roofing && f.roofColor == look.roofColor &&
           f.trimColor == look.trimColor;
}

} // namespace hewn
