// Editor-only translation unit (a firmware build compiles nothing from it).
#ifdef DEKI_EDITOR

// The cards' shader use (deki-rendering's ShaderUses.h): "impostor", a
// program of its own beside the meshes' (Deki3D::Material3D::shaderUse). It
// starts with the meshes' head, so a card reads the scene's light, shadows,
// weather and haze as a mesh does; its vertex and pixel stages are the
// file's own (assets/shaders/impostor.shader, or a copy of it):
//
//   Card CardVertex(VertexIn v)    lays a corner of a card out
//   float4 CardPixel(Card i)       colours a pixel of it

#include "deki-3d/editor/MeshShaderUse.h"
#include "deki-rendering/editor/ShaderUses.h"

#include <string>

namespace DekiImpostors
{
namespace
{

const char* const kCardShaderHead = R"(
struct VertexIn
{
    [[vk::location(0)]] float3 position : POSITION;
    [[vk::location(1)]] float3 normal : NORMAL;
    [[vk::location(2)]] float2 uv : TEXCOORD0;
    [[vk::location(3)]] float4 color : COLOR0;
};

// What CardVertex hands CardPixel.
struct Card
{
    float4 clip : SV_Position;
    [[vk::location(0)]] float4 at01 : TEXCOORD0;      // where the pixel is on pictures 0 (xy) and 1 (zw)
    [[vk::location(1)]] float4 at2Shows : TEXCOORD1;  // and on picture 2 (xy); z how much of the card shows
    // Each picture's corner of the image (xy) and how far a texel moves for
    // a whole depth (zw).
    [[vk::location(2)]] float4 place0 : TEXCOORD2;
    [[vk::location(3)]] float4 place1 : TEXCOORD3;
    [[vk::location(4)]] float4 place2 : TEXCOORD4;
    [[vk::location(5)]] float3 share : TEXCOORD5;     // how much of the pixel each picture is
    [[vk::location(6)]] float4 turn : TEXCOORD6;      // how the object is turned
    [[vk::location(7)]] float3 position : TEXCOORD7;  // world space
    // The haze between the eye and the corner: its colour times how much of
    // it there is (rgb), and how much (a).
    [[vk::location(8)]] float4 haze : TEXCOORD8;
    // From a place on the card to the object's nearest side, world space.
    [[vk::location(9)]] float3 deep : TEXCOORD9;
    // For a card that is whole, its two strongest lights, in the object's own
    // space: A towards the first (xyz) and its red; B its green and blue,
    // and towards the second (x, y); C towards the second (z) and its
    // colour; D the world's up.
    [[vk::location(10)]] float4 lightA : TEXCOORD10;
    [[vk::location(11)]] float4 lightB : TEXCOORD11;
    [[vk::location(12)]] float4 lightC : TEXCOORD12;
    [[vk::location(13)]] float4 lightD : TEXCOORD13;
};
)";

const char* const kCardShaderTail = R"(
Card VertexMain(VertexIn v)
{
    return CardVertex(v);
}

float4 FragmentMain(Card i) : SV_Target0
{
    return CardPixel(i);
}
)";

struct CardShaderUseRegistrar
{
    CardShaderUseRegistrar()
    {
        DekiRendering::ShaderUse use;
        use.name = "impostor";
        use.hooks = { { "CardVertex", "DEKI_CARD_VERTEX", true }, { "CardPixel", "DEKI_CARD_PIXEL", true } };
        use.head = std::string(Deki3D::MeshShaderHead()) + kCardShaderHead;
        use.tail = kCardShaderTail;
        DekiRendering::RegisterShaderUse(use);
    }
};
CardShaderUseRegistrar s_CardShaderUseRegistrar;

}  // namespace
}  // namespace DekiImpostors

#endif  // DEKI_EDITOR
