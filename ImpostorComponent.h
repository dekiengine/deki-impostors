#pragma once

#include "DekiImpostorsAPI.h"
#include "ImpostorAsset.h"

#include "deki-3d/MeshStandInComponent.h"
#include "deki-rendering/ShaderAsset.h"

#include <deki/assets/AssetRef.h>
#include <deki/reflection/Property.h>

#include <cstdint>

namespace DekiImpostors
{

/// Draws the Mesh on the same object as a flat card, from pictures of it,
/// while it is small on the screen: one card where the mesh is hundreds or
/// thousands of triangles. The editor bakes the pictures from whatever the
/// Mesh draws (a model, a tree grown in code) and saves them in the project,
/// by itself when they are missing or the mesh changed, or when Bake in the
/// Inspector is pressed.
///
/// A GPU draws the card with the cards' shader (ImpostorCards.h): the three
/// pictures round the line of sight blended, lit as the mesh is. The
/// software rasteriser draws the one picture nearest, lit as a whole.
DEKI_CATEGORY("3D")
DEKI_DESCRIPTION("Draws the Mesh on the same object as a flat picture of it while it is small on the screen. The "
                 "editor bakes the pictures by itself.")
class DEKI_IMPOSTORS_API ImpostorComponent : public Deki3D::MeshStandInComponent
{
public:
    ImpostorComponent();
    ~ImpostorComponent() override;

    DEKI_TOOLTIP("The pictures of the mesh. The editor bakes them from what the Mesh on this object draws, and "
                 "again whenever the mesh changes.")
    DEKI_EXPORT
    Deki::AssetRef<DekiImpostors::ImpostorAsset> pictures;

    DEKI_TOOLTIP("The mesh draws as its picture while it is fewer pixels across than this. A picture is only as "
                 "sharp as it was baked, so keep this near the baked size.")
    DEKI_RANGE(0, 4096)
    DEKI_EXPORT
    float pixels = 96.0f;

    DEKI_TOOLTIP("Blends the three pictures nearest the line of sight, so one turns into the next as the object "
                 "turns. Off, the nearest alone is drawn: a third of the work a pixel on a small GPU, and the "
                 "picture changes at once.")
    DEKI_EXPORT
    bool blend = true;

    DEKI_TOOLTIP("The shader that lays the card out and draws it: this package's shaders/impostor.shader, or your "
                 "own copy.")
    DEKI_EXPORT
    Deki::AssetRef<DekiRendering::ShaderAsset> shader;

    DEKI_GROUP("Bake")
    DEKI_TOOLTIP("How many pictures to a side of the grid: 16 is 256 pictures, from all round the mesh and above it. "
                 "More turn more smoothly and take more room: with 8, parts of the mesh show twice between "
                 "pictures. 4, 8 or 16.")
    DEKI_RANGE(4, 16)
    DEKI_EXPORT
    int32_t frames = 16;

    DEKI_GROUP("Bake")
    DEKI_TOOLTIP("How many pixels across each picture is, a power of two. Sixteen 64-pixel pictures to a side is a "
                 "1024-pixel image twice over, 8 MB in memory and 2 MB compressed.")
    DEKI_RANGE(16, 256)
    DEKI_EXPORT
    int32_t pictureSize = 64;

    /// What the pictures were baked from: a stamp of the mesh as it was
    /// pictured and of the settings above. The editor bakes again when the
    /// mesh's own stamp is another. 0: never baked.
    DEKI_EDITOR_ONLY
    DEKI_EXPORT
    int32_t bakedFrom = 0;

    /// The pictures once they have loaded; null before that, with none
    /// assigned, or when the file is not an impostor.
    const ImpostorAsset* Pictures() const
    {
        const ImpostorAsset* loaded = pictures.HasGuid() ? pictures.Get() : nullptr;
        return loaded && loaded->Valid() ? loaded : nullptr;
    }

    float GivesWayAt() const override { return Pictures() ? pixels : 0.0f; }
    const Deki3D::Mesh3D* ProvideStandIn(const Deki3D::MeshView& view, float shows, bool onGpu,
                                         const Deki3D::Material3D*& outMaterials, uint16_t& outCount) override;

private:
    Deki3D::Mesh3D m_Card;
    Deki3D::Submesh3D m_Part;
    Deki3D::Material3D m_Material;
    Deki3D::VertexPNTC m_Corners[4];
    uint16_t m_Indices[6];
    const ImpostorAsset* m_Written = nullptr;  // whose card m_Corners hold, for a GPU
    uint32_t m_WrittenRevision = 0;
};

}  // namespace DekiImpostors
