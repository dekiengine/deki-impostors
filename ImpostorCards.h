#pragma once

// Impostors as a GPU draws them: each a card of four corners, all at the
// object's middle. The shader (assets/shaders/impostor.shader) lays every
// card out facing whatever looks at it, the camera or a light casting
// shadows, and picks the pictures round that line of sight, so a mesh of
// thousands of cards, each object with its own place, turn and size, is one
// draw.
//
// A package that draws many objects (a forest, a field of rocks) writes a
// card for each into a mesh of its own with WriteCard and draws it with
// CardMaterial. The Impostor component does the same with one.
//
// A corner, as a Deki3D::VertexPNTC:
//   position   the object's middle, in the mesh's own space
//   normal     how the object is turned: a rotation's x, y and z (CardTurn)
//   u, v       the object's radius and half its height, at its size
//   color      red and green: which corner, 0 or 255 across and up

#include "DekiImpostorsAPI.h"
#include "ImpostorAsset.h"

#include "deki-3d/Mesh3D.h"

#include <deki/Vector.h>

#include <algorithm>
#include <cmath>
#include <cstdint>

namespace DekiRendering
{
class ShaderAsset;
}

namespace DekiImpostors
{

/// What the cards' shader is drawn as (Deki3D::Material3D::shaderUse).
constexpr const char* kCardShaderUse = "impostor";
/// This package's impostor.shader (its GUID comes from its path in the
/// package).
constexpr const char* kCardShaderGuid = "7ba1fe80-59cb-6eb7-a3ae-c5acc95a45d6";

constexpr int kCardCorners = 4;
constexpr int kCardIndices = 6;

/// A card starts to come in over its mesh while the object is this much
/// larger on the screen than the size its mesh gives way at.
constexpr float kCardComesIn = 1.3f;

/// How an object is turned: a rotation as a quaternion's four numbers, w
/// never below 0, so three of them tell the fourth.
struct CardTurn
{
    float x = 0.0f;
    float y = 0.0f;
    float z = 0.0f;
    float w = 1.0f;

    /// Turned `radians` round its own up.
    static CardTurn Round(float radians)
    {
        CardTurn turn;
        turn.y = std::sin(radians * 0.5f);
        turn.w = std::cos(radians * 0.5f);
        return turn.Upright();
    }

    /// The rotation that takes x, y and z to `right`, `up` and `forward`:
    /// three unit vectors square to each other.
    static CardTurn FromAxes(const Deki::Vector3& right, const Deki::Vector3& up, const Deki::Vector3& forward)
    {
        CardTurn turn;
        const float trace = right.x + up.y + forward.z;
        if (trace > 0.0f)
        {
            const float s = std::sqrt(trace + 1.0f) * 2.0f;
            turn.w = 0.25f * s;
            turn.x = (up.z - forward.y) / s;
            turn.y = (forward.x - right.z) / s;
            turn.z = (right.y - up.x) / s;
        }
        else if (right.x > up.y && right.x > forward.z)
        {
            const float s = std::sqrt(1.0f + right.x - up.y - forward.z) * 2.0f;
            turn.w = (up.z - forward.y) / s;
            turn.x = 0.25f * s;
            turn.y = (up.x + right.y) / s;
            turn.z = (forward.x + right.z) / s;
        }
        else if (up.y > forward.z)
        {
            const float s = std::sqrt(1.0f + up.y - right.x - forward.z) * 2.0f;
            turn.w = (forward.x - right.z) / s;
            turn.x = (up.x + right.y) / s;
            turn.y = 0.25f * s;
            turn.z = (forward.y + up.z) / s;
        }
        else
        {
            const float s = std::sqrt(1.0f + forward.z - right.x - up.y) * 2.0f;
            turn.w = (right.y - up.x) / s;
            turn.x = (forward.x + right.z) / s;
            turn.y = (forward.y + up.z) / s;
            turn.z = 0.25f * s;
        }
        return turn.Upright();
    }

    /// `v` turned by it.
    Deki::Vector3 Turned(const Deki::Vector3& v) const
    {
        const Deki::Vector3 axis(x, y, z);
        const Deki::Vector3 once = Cross(axis, v) + v * w;
        return v + Cross(axis, once) * 2.0f;
    }

private:
    static Deki::Vector3 Cross(const Deki::Vector3& a, const Deki::Vector3& b)
    {
        return Deki::Vector3(a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x);
    }

    /// The same rotation with w not below 0.
    CardTurn Upright() const
    {
        CardTurn turn = *this;
        if (turn.w < 0.0f)
        {
            turn.x = -turn.x;
            turn.y = -turn.y;
            turn.z = -turn.z;
            turn.w = -turn.w;
        }
        return turn;
    }
};

/// One object drawn as a card: where its own origin is in the mesh's space,
/// how it is turned, and how many times its baked size it is.
struct ImpostorCard
{
    Deki::Vector3 place;
    CardTurn turn;
    float size = 1.0f;
};

/// The middle of `card`'s object, in the mesh's space: where its corners
/// are.
inline Deki::Vector3 CardMiddle(const ImpostorShape& shape, const ImpostorCard& card)
{
    return card.place + card.turn.Turned(shape.middle * card.size);
}

/// Writes the kCardCorners corners of `card`, an object pictured as `shape`.
DEKI_IMPOSTORS_API void WriteCard(const ImpostorShape& shape, const ImpostorCard& card, Deki3D::VertexPNTC* out);

/// Writes the kCardIndices indices of the card whose first corner is vertex
/// `first`.
template <typename Index>
void WriteCardIndices(uint32_t first, Index* out)
{
    constexpr int kOrder[kCardIndices] = { 0, 1, 2, 0, 2, 3 };
    for (int i = 0; i < kCardIndices; ++i)
    {
        out[i] = static_cast<Index>(first + static_cast<uint32_t>(kOrder[i]));
    }
}

/// How the cards of a material are drawn.
struct CardLook
{
    /// Each card comes in by itself over the mesh under it, from when its
    /// object is kCardComesIn times this many pixels tall on the screen
    /// (CardPixels) to when it is this many. For cards in a mesh of many
    /// objects, with a material laid over (opacity a little under 1): the
    /// cards of objects larger than that draw nothing. 0: every card whole.
    float givesWay = 0.0f;
    /// The three pictures round the line of sight blended, so one turns into
    /// the next. Off, the nearest alone: a third of the reads a pixel, and
    /// the picture changes at once as the object turns.
    bool blend = true;
};

/// The material that draws cards of `pictures` with `shader` (this
/// package's impostor.shader, or a copy). The caller sets its shading and
/// opacity.
DEKI_IMPOSTORS_API Deki3D::Material3D CardMaterial(const ImpostorAsset& pictures,
                                                   const DekiRendering::ShaderAsset* shader, const CardLook& look);

/// How many pixels tall an object pictured as `shape`, at `size`, is on the
/// screen `distance` away, as the cards' shader measures it: `pixelsAtOne`
/// is Deki3D::MeshView's.
inline float CardPixels(const ImpostorShape& shape, float size, float distance, float pixelsAtOne)
{
    return 2.0f * shape.Reach() * size * pixelsAtOne / std::max(distance, 1e-6f);
}

}  // namespace DekiImpostors
