#include "ImpostorCards.h"

#include "deki-rendering/ShaderAsset.h"

namespace DekiImpostors
{

void WriteCard(const ImpostorShape& shape, const ImpostorCard& card, Deki3D::VertexPNTC* out)
{
    constexpr uint32_t kAcross[kCardCorners] = { 0u, 255u, 255u, 0u };
    constexpr uint32_t kUp[kCardCorners] = { 0u, 0u, 255u, 255u };
    const Deki::Vector3 middle = CardMiddle(shape, card);
    for (int corner = 0; corner < kCardCorners; ++corner)
    {
        Deki3D::VertexPNTC& vertex = out[corner];
        vertex.position = middle;
        vertex.normal = Deki::Vector3(card.turn.x, card.turn.y, card.turn.z);
        vertex.u = shape.radius * card.size;
        vertex.v = shape.halfHeight * card.size;
        vertex.color = 0xFF000000u | (kUp[corner] << 8) | kAcross[corner];
    }
}

Deki3D::Material3D CardMaterial(const ImpostorAsset& pictures, const DekiRendering::ShaderAsset* shader,
                                const CardLook& look)
{
    Deki3D::Material3D material;
    material.texture = &pictures.Pictures();
    material.alphaTest = true;
    material.doubleSided = true;
    material.shader = shader;
    material.shaderUse = kCardShaderUse;
    // What impostor.shader reads: uParams, and the bytes of uColor.
    const ImpostorShape& shape = pictures.Shape();
    material.shaderParams = Deki::Vector3(shape.lowest, look.givesWay, 0.0f);
    const uint32_t below = pictures.Surface() == SurfaceLayer::Below ? 255u : 0u;
    material.shaderColor = 0xFF000000u | (below << 8) | static_cast<uint32_t>(std::min<int>(shape.frames, 255));
    material.shaderVariant = look.blend ? 0 : 1;
    return material;
}

}  // namespace DekiImpostors
