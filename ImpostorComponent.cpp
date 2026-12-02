#include "ImpostorComponent.h"

#include "ImpostorCards.h"

#include "deki-3d/Mesh3DBackend.h"  // NextRevision

#include <algorithm>

namespace DekiImpostors
{

ImpostorComponent::ImpostorComponent()
{
    shader.guid = kCardShaderGuid;
    m_Card.vertices = m_Corners;
    m_Card.vertexCount = kCardCorners;
    m_Card.layout = Deki3D::LayoutPNTC();
    m_Card.indices = m_Indices;
    m_Card.indexCount = kCardIndices;
    m_Card.indexBytes = 2;
    m_Card.submeshes = &m_Part;
    m_Card.submeshCount = 1;
    m_Part.indexCount = kCardIndices;
    WriteCardIndices<uint16_t>(0, m_Indices);
}

ImpostorComponent::~ImpostorComponent() = default;

const Deki3D::Mesh3D* ImpostorComponent::ProvideStandIn(const Deki3D::MeshView& view, float shows, bool onGpu,
                                                        const Deki3D::Material3D*& outMaterials, uint16_t& outCount)
{
    const ImpostorAsset* asset = Pictures();
    if (!asset)
    {
        return nullptr;
    }
    const ImpostorShape& shape = asset->Shape();
    const Deki3D::Texture3D& image = asset->Pictures();
    outMaterials = &m_Material;
    outCount = 1;

    if (onGpu)
    {
        const DekiRendering::ShaderAsset* cards = shader.HasGuid() ? shader.Get() : nullptr;
        if (!cards)
        {
            return nullptr;  // not loaded yet, or none: the mesh goes on being drawn
        }
        // One card at the object's own place; the shader does the rest.
        if (m_Written != asset || m_WrittenRevision != image.revision)
        {
            m_Written = asset;
            m_WrittenRevision = image.revision;
            WriteCard(shape, ImpostorCard{}, m_Corners);
            const float reach = shape.Reach() * 1.1f;
            m_Card.boundsMin = shape.middle - Deki::Vector3(reach, reach, reach);
            m_Card.boundsMax = shape.middle + Deki::Vector3(reach, reach, reach);
            m_Card.revision = Deki3D::NextRevision();
        }
        CardLook look;
        look.blend = blend;
        m_Material = CardMaterial(*asset, cards, look);
        m_Material.opacity = shows;
        return &m_Card;
    }

    // In software: the one picture nearest the line of sight, on a card
    // where it was taken, lit as a whole.
    Deki::Vector3 toward = view.eye - shape.middle;
    if (toward.LengthSquared() < 1e-12f)
    {
        return nullptr;  // the eye is at its middle: there is no side to see it from
    }
    toward.Normalize();
    float gridI = 0.0f;
    float gridJ = 0.0f;
    GridPlaceOf(shape, toward, gridI, gridJ);
    const ImpostorBlend nearest = BlendAt(shape, gridI, gridJ);
    const int i = nearest.i[0];
    const int j = nearest.j[0];
    const ImpostorFrame frame = FrameAt(shape, i, j);
    // Half a texel in from the picture's edge, so its neighbours never show.
    const float left = (static_cast<float>(i * asset->FrameWidth()) + 0.5f) / static_cast<float>(image.width);
    const float right = (static_cast<float>((i + 1) * asset->FrameWidth()) - 0.5f) / static_cast<float>(image.width);
    const float top = (static_cast<float>(j * asset->FrameHeight()) + 0.5f) / static_cast<float>(image.height);
    const float bottom =
        (static_cast<float>((j + 1) * asset->FrameHeight()) - 0.5f) / static_cast<float>(image.height);
    const float across[kCardCorners] = { -1.0f, 1.0f, 1.0f, -1.0f };
    const float up[kCardCorners] = { -1.0f, -1.0f, 1.0f, 1.0f };
    Deki::Vector3 low(1e30f, 1e30f, 1e30f);
    Deki::Vector3 high(-1e30f, -1e30f, -1e30f);
    for (int corner = 0; corner < kCardCorners; ++corner)
    {
        Deki3D::VertexPNTC& vertex = m_Corners[corner];
        vertex.position = shape.middle + frame.right * (across[corner] * frame.halfWidth) +
                          frame.up * (up[corner] * frame.halfHeight);
        vertex.normal = (frame.toward + Deki::Vector3(0.0f, 0.5f, 0.0f)).Normalized();
        vertex.u = across[corner] < 0.0f ? left : right;
        vertex.v = up[corner] < 0.0f ? bottom : top;
        vertex.color = 0xFFFFFFFFu;
        low = Deki::Vector3(std::min(low.x, vertex.position.x), std::min(low.y, vertex.position.y),
                            std::min(low.z, vertex.position.z));
        high = Deki::Vector3(std::max(high.x, vertex.position.x), std::max(high.y, vertex.position.y),
                             std::max(high.z, vertex.position.z));
    }
    m_Card.boundsMin = low;
    m_Card.boundsMax = high;
    m_Card.revision = 0;  // written anew each time
    m_Written = nullptr;
    m_Material = Deki3D::Material3D{};
    m_Material.texture = &image;
    m_Material.alphaTest = true;
    return &m_Card;
}

}  // namespace DekiImpostors
