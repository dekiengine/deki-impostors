// The cards of deki-impostors: objects drawn as flat pictures of themselves.
//
// Every corner of a card arrives at its object's middle. CardVertex lays the
// card out facing whatever looks at it (the camera, a mirror, or a light
// casting shadows) and finds the three pictures round that line of sight.
// CardPixel blends them, each moved by its baked depth so the three show the
// same spot, and lights the pixel from the baked normal, as the mesh the
// pictures are of is lit. The method is Ryan Brucks' octahedral impostors,
// which Amplify Impostors also follows; the grid is ImpostorFrames.h's.
//
// What ImpostorCards.h gives it:
//
//   position     the object's middle, in the mesh's own space
//   normal       how the object is turned: a rotation's x, y and z, its w
//                never below 0
//   uv           the object's radius and half its height, at its size
//   color        red and green: which corner, 0 or 1 across and up
//   uTexture     the pictures, with the surface image (normals, and how near
//                the surface is in alpha) to their right or below them
//   uParams      x the lowest elevation pictured, radians; y how many pixels
//                tall an object is when its card has come in whole, 0 for
//                every card whole
//   uColor       red: the pictures to a side of the grid, as a byte; green:
//                0 the surface image is to the right, 1 below
//   uVariant     0 the three pictures blended, 1 the nearest alone
//   uOpacity     below 1 the cards are laid over their meshes, and drawn
//                nearer the eye by as much as the object reaches towards it

static const float kHalfPi = 1.57079633;
static const float kRoom = 1.06;         // a picture taken from one side reaches past the object from another
static const float kComesIn = 1.3;       // ImpostorCards.h's kCardComesIn
static const float kLeastShare = 0.02;   // a picture counting for less is not worth its reads
static const float kEdge = 0.012;        // of a picture: its neighbours never show
static const float kLitSide = 0.4;       // of a card's second light, the share of its shadow read on its lit side

// `v` turned by the rotation `turn`.
float3 Turned(float4 turn, float3 v)
{
    return v + 2.0 * cross(turn.xyz, cross(turn.xyz, v) + turn.w * v);
}

// The line of sight through a point at `clip`, towards whatever looks, unit,
// in the mesh's own space: read from the view itself, so it holds for a
// camera and for a light without perspective.
float3 SightAt(float4 clip)
{
    float3 sight = cross(uMvp[0].xyz * clip.w - uMvp[3].xyz * clip.x, uMvp[1].xyz * clip.w - uMvp[3].xyz * clip.y);
    // Towards the viewer: depth falls that way.
    if (dot(uMvp[2].xyz, sight) * clip.w - dot(uMvp[3].xyz, sight) * clip.z > 0.0)
    {
        sight = -sight;
    }
    return normalize(sight);
}

// A picture's axes, from the direction it is taken from (FrameToward).
void AxesOf(float3 toward, out float3 right, out float3 up)
{
    const float level = length(toward.xz);
    right = level > 1e-4 ? float3(toward.z, 0.0, -toward.x) / level : float3(1.0, 0.0, 0.0);
    up = cross(toward, right);
}

// Where the picture at `place` of the grid was taken from (FrameAt).
float3 PictureToward(float2 place, float last, float lowest)
{
    const float2 uv = place / last * 2.0 - 1.0;
    const float3 square = float3((uv.x + uv.y) * 0.5, 0.0, (uv.x - uv.y) * 0.5);
    const float y = 1.0 - abs(square.x) - abs(square.z);
    const float folded = asin(saturate(y / length(float3(square.x, y, square.z))));
    const float elevation = lowest + folded * (kHalfPi - lowest) / kHalfPi;
    const float level = length(square.xz);
    const float2 heading = level > 1e-5 ? square.xz / level : float2(1.0, 0.0);
    return float3(heading.x * cos(elevation), sin(elevation), heading.y * cos(elevation));
}

// The place on the grid of a line of sight (GridPlaceOf).
float2 GridPlaceOf(float3 toward, float last, float lowest)
{
    const float elevation = clamp(asin(clamp(toward.y, -1.0, 1.0)), lowest, kHalfPi);
    const float folded = (elevation - lowest) / (kHalfPi - lowest) * kHalfPi;
    const float level = length(toward.xz);
    const float2 heading = level > 1e-5 ? toward.xz / level : float2(1.0, 0.0);
    const float3 unfolded = float3(heading.x * cos(folded), sin(folded), heading.y * cos(folded));
    const float2 square = unfolded.xz / (abs(unfolded.x) + abs(unfolded.y) + abs(unfolded.z));
    return clamp(float2(square.x + square.y, square.x - square.y) * 0.5 + 0.5, 0.0, 1.0) * last;
}

// Where the corner `onCard` of a card, seen along `toward`, falls on the
// picture at `gridPlace` (`at`, 0 to 1 across it and down it), and in `place`
// the picture's corner of the image (xy) and how far a texel moves for a
// whole depth (zw): a place on the card is seen along the line of sight, and
// where that line meets the picture's own plane is the place on the picture.
// `toward` is the corner's own line of sight, not the card's: a near object
// is seen in perspective, its near side larger than a picture taken from far
// away shows it, and each corner's own line puts that back.
void PlaceOn(float2 gridPlace, float3 toward, float3 onCard, float2 extent, float last, float lowest,
             float2 pictureSize, out float2 at, out float4 place)
{
    const float3 from = PictureToward(gridPlace, last, lowest);
    float3 right, up;
    AxesOf(from, right, up);
    // What the picture covers: the cylinder round the object as seen from there.
    const float2 covers = float2(extent.x, extent.y * length(from.xz) + extent.x * abs(from.y));
    const float turned = max(dot(toward, from), 0.2);
    const float3 there = onCard - toward * (dot(onCard, from) / turned);
    at = float2(dot(there, right) / covers.x, -dot(there, up) / covers.y) * 0.5 + 0.5;
    place.xy = gridPlace * pictureSize;
    place.zw = float2(dot(toward, right) / covers.x, -dot(toward, up) / covers.y) * (0.5 * length(extent) / turned);
}

// The two lights that reach a card at `position` (world space) the most:
// towards each (unit, world space) and its colour there, shadows, the
// clouds' shade and distance taken in (LightPieces and ShadowsAtUnder, once
// for the card). Any further light is left out: a card this small does not
// show it. `beyond` is how far the object reaches from its middle, in world
// units. `inside0` is how much of the first light's share gets inside the
// object, where the object shades itself: 1 when it casts no shadow.
void CardLights(float3 position, float beyond, out float3 toward0, out float3 colour0, out float3 toward1,
                out float3 colour1, out float inside0)
{
    toward0 = float3(0.0, 1.0, 0.0);
    toward1 = float3(0.0, 1.0, 0.0);
    colour0 = float3(0.0, 0.0, 0.0);
    colour1 = float3(0.0, 0.0, 0.0);
    inside0 = 1.0;
    // An object shades part of itself, a tree's lower tiers lying in its
    // upper ones' shadow: its shadow is read at its middle, inside it and all
    // in its own shadow, and on its side towards the light that casts it,
    // none of it. What other things cast falls on both. The first light's
    // colour is its lit side's, and each pixel takes from it by how it faces
    // the light (CardPixel): a tree's tiers stay bright on top and dark
    // under, as its mesh's are. The second light takes the two weighed.
    float3 shadowAt = position;
    for (int caster = 0; caster < uLightCount; caster++)
    {
        if (uLightCone[caster].z > 0.5)
        {
            const float4 at = uLightPosition[caster];
            const float3 toward = at.w > 0.5 ? normalize(at.xyz - position) : -uLightDirection[caster].xyz;
            shadowAt = position + toward * beyond;
            break;
        }
    }
    const float clouds = CloudShadeAt(position);
    const float3 lit = float3(1.0, 1.0, 1.0);
    const float2 middle = ShadowsAtUnder(clouds, lit, lit, position);
    const float2 side = ShadowsAtUnder(clouds, lit, lit, shadowAt);
    for (int i = 0; i < uLightCount; i++)
    {
        const float4 at = uLightPosition[i];
        const float3 travels = uLightDirection[i].xyz;
        float3 toward = -travels;
        float share = uCloudThrough;
        if (at.w > 0.5)
        {
            share = 1.0;
            toward = at.xyz - position;
            const float range = uLightDirection[i].w;
            const float d2 = dot(toward, toward);
            const float t = 1.0 - d2 / (range * range);
            if (t <= 0.0)
            {
                continue;
            }
            share = t * t;
            if (d2 > 0.0)
            {
                toward *= rsqrt(d2);
            }
            if (at.w > 1.5)
            {
                const float4 cone = uLightCone[i];
                const float s = saturate((-dot(toward, travels) - cone.x) / (cone.y - cone.x));
                share *= s * s * (3.0 - 2.0 * s);
            }
        }
        const float map = uLightCone[i].z;
        float inside = 1.0;
        if (uShadowMaps == 2 && map > 1.5)
        {
            share *= side.y;
            inside = side.y > 1e-3 ? saturate(middle.y / side.y) : 1.0;
        }
        else if (uShadowMaps > 0 && map > 0.5)
        {
            share *= side.x;
            inside = side.x > 1e-3 ? saturate(middle.x / side.x) : 1.0;
        }
        else if (uCloudShade != 0 && at.w < 0.5)
        {
            share *= clouds;
        }
        const float3 colour = uLightColor[i].rgb * share;
        const float strength = dot(colour, float3(0.3, 0.6, 0.1));
        if (strength > dot(colour0, float3(0.3, 0.6, 0.1)))
        {
            toward1 = toward0;
            colour1 = colour0 * lerp(inside0, 1.0, kLitSide);
            toward0 = toward;
            colour0 = colour;
            inside0 = inside;
        }
        else if (strength * lerp(inside, 1.0, kLitSide) > dot(colour1, float3(0.3, 0.6, 0.1)))
        {
            toward1 = toward;
            colour1 = colour * lerp(inside, 1.0, kLitSide);
        }
    }
}

Card CardVertex(VertexIn v)
{
    const float lowest = uParams.x;
    const float frames = floor(uColor.r * 255.0 + 0.5);
    const float last = frames - 1.0;
    const float2 beside = uColor.g > 0.5 ? float2(0.0, 0.5) : float2(0.5, 0.0);
    const float2 pictureSize = (1.0 - beside) / frames;
    const float4 turn = float4(v.normal, sqrt(max(1.0 - dot(v.normal, v.normal), 0.0)));
    const float2 extent = v.uv;
    const float2 corner = v.color.rg * 2.0 - 1.0;

    // The line of sight through the object's middle, in the object's own space.
    const float4 middle = mul(uMvp, float4(v.position, 1.0));
    const float3 sight = SightAt(middle);
    const float3 toward = Turned(float4(-turn.xyz, turn.w), sight);

    // The card: as wide and as tall as the object is from here, and a little over.
    float3 right, up;
    AxesOf(toward, right, up);
    const float level = length(toward.xz);
    const float tall = extent.y * level + extent.x * abs(toward.y);
    const float3 onCard = right * (corner.x * extent.x * kRoom) + up * (corner.y * tall * kRoom);
    float3 position = v.position + Turned(turn, onCard);

    // How much of the card shows: each comes in by itself as its object
    // gets small on the screen. A light's view of it is always whole.
    float shows = 1.0;
    if (uCasting == 0 && uParams.y > 0.0)
    {
        const float3 world = mul(uModel, float4(v.position, 1.0)).xyz;
        const float pixels = length(extent) * length(uMvp[1].xyz) * uViewport.y / max(length(uEye - world), 1e-4);
        shows = 1.0 - smoothstep(uParams.y, uParams.y * kComesIn, pixels);
    }
    if (uLaidOver != 0 && uCasting == 0)
    {
        if (shows <= 0.0)
        {
            // Not come in yet: all four corners at one point, no pixels.
            position = v.position;
        }
        else
        {
            // Laid over its own mesh, the card is drawn nearer the eye by as
            // much as the object reaches towards it, each corner along its
            // own line of sight: it lands on the same pixels, in front of
            // the mesh it stands in the middle of. Never past the eye.
            const float4 clip = mul(uMvp, float4(position, 1.0));
            const float perspective = length(uMvp[3].xyz);
            float nearer = (extent.x * level + extent.y * abs(toward.y)) * 1.05;
            if (perspective > 1e-6)
            {
                nearer = min(nearer, clip.w / perspective * 0.9);
            }
            position += SightAt(clip) * nearer;
        }
    }
    if (uCasting != 0)
    {
        // Into a shadow map, the card stands nearer the light by the map's
        // bias (what the backend's lift left of it) and half the object: it
        // then shades its own middle and the ground round it as the object
        // would, not a flat picture through its middle that the bias lifts
        // out of its own shadow. Its shadow's outline is the same.
        const float depthPerUnit = 0.5 * length(uMvp[2].xyz);
        position += sight * (uShadowBias.x / max(depthPerUnit, 1e-6) + 0.5 * length(extent));
    }

    Card o;
    o.clip = mul(uMvp, float4(position, 1.0));
    o.position = mul(uModel, float4(position, 1.0)).xyz;
    o.turn = turn;
    // From the card to the object's nearest side, towards the viewer.
    o.deep = mul((float3x3)uModel, Turned(turn, toward) * length(extent));
    // A card that is whole, not coming in over its mesh, is small on the
    // screen: its lights are worked out once, here, for all of it. A pixel
    // of it then reads its pictures and takes two dot products.
    o.lightA = float4(0.0, 1.0, 0.0, 0.0);
    o.lightB = float4(0.0, 0.0, 0.0, 1.0);
    o.lightC = float4(0.0, 0.0, 0.0, 0.0);
    o.lightD = float4(0.0, 1.0, 0.0, 1.0);
    if (uLaidOver == 0 && uCasting == 0 && uShading != 0)
    {
        float3 toward0, colour0, toward1, colour1;
        float inside0;
        const float beyond = length(mul((float3x3)uModel, Turned(turn, float3(0.0, 0.0, length(extent)))));
        CardLights(mul(uModel, float4(v.position, 1.0)).xyz, beyond, toward0, colour0, toward1, colour1, inside0);
        const float4 back = float4(-turn.xyz, turn.w);
        const float3 toward0Own = Turned(back, mul(toward0, (float3x3)uNormalMatrix));
        const float3 toward1Own = Turned(back, mul(toward1, (float3x3)uNormalMatrix));
        const float3 upOwn = Turned(back, mul(float3(0.0, 1.0, 0.0), (float3x3)uNormalMatrix));
        o.lightA = float4(toward0Own, colour0.r);
        o.lightB = float4(colour0.gb, toward1Own.xy);
        o.lightC = float4(toward1Own.z, colour1);
        o.lightD = float4(upOwn, inside0);
    }

    // The three pictures round the line of sight: the corners of the
    // triangle of the grid it falls in (BlendAt), the nearest first.
    const float2 grid = GridPlaceOf(toward, last, lowest);
    const float2 cell = clamp(floor(grid), 0.0, last - 1.0);
    const float2 along = saturate(grid - cell);
    float2 place0 = cell;
    float2 place1 = cell + float2(1.0, 0.0);
    float2 place2 = cell + float2(0.0, 1.0);
    float3 share = float3(1.0 - along.x - along.y, along.x, along.y);
    if (along.x + along.y >= 1.0)
    {
        place0 = cell + 1.0;
        share = float3(along.x + along.y - 1.0, 1.0 - along.y, 1.0 - along.x);
    }
    if (share.y > share.x)
    {
        const float2 swapped = place0;
        place0 = place1;
        place1 = swapped;
        share.xy = share.yx;
    }
    if (share.z > share.x)
    {
        const float2 swapped = place0;
        place0 = place2;
        place2 = swapped;
        share.xz = share.zx;
    }
    // Mostly the nearest: the others come in only close to where they take
    // over, so going round the object one picture turns into the next
    // without the object showing twice for long.
    share = share * share * share;
    share /= share.x + share.y + share.z;
    share.yz *= step(kLeastShare, share.yz);
    if (uVariant == 1)
    {
        share.yz = float2(0.0, 0.0);
    }
    share /= share.x + share.y + share.z;

    // Each corner along its own line of sight.
    const float3 ray =
        Turned(float4(-turn.xyz, turn.w), SightAt(mul(uMvp, float4(v.position + Turned(turn, onCard), 1.0))));
    float2 at0, at1, at2;
    PlaceOn(place0, ray, onCard, extent, last, lowest, pictureSize, at0, o.place0);
    PlaceOn(place1, ray, onCard, extent, last, lowest, pictureSize, at1, o.place1);
    PlaceOn(place2, ray, onCard, extent, last, lowest, pictureSize, at2, o.place2);
    o.at01 = float4(at0, at1);
    o.at2Shows = float4(at2, shows, 0.0);
    o.share = share;

    // The haze: thicker with distance, leaning to its sun colour round the
    // sun. Per vertex, so a pixel pays one blend.
    o.haze = float4(0.0, 0.0, 0.0, 0.0);
    if (uHazed != 0 && (uHaze.a > 0.0 || uFog.x > 0.0) && uCasting == 0)
    {
        const float3 away = o.position - uEye;
        const float distance = length(away);
        const float amount = HazeAmount(o.position);
        float sunward = saturate(dot(away, uHazeToward) / max(distance, 1e-6));
        sunward *= sunward;
        sunward *= sunward;
        o.haze = float4(lerp(uHaze.rgb, uHazeSun, sunward) * amount, amount);
    }
    return o;
}

// One picture at `at` of it: its colour and coverage, and in `facing` which
// way its surface faces there, in the object's own space. The picture was
// taken from one side and is seen from another, so its texel is moved, by
// how near its surface is, to where that surface is seen from here: the
// three pictures then show the same spot. A moved texel stays in its own
// picture. In `nearness`, how near the surface is there: -1 to 1 for the
// object's far side to its near one.
float4 PictureAt(float2 at, float4 place, float2 pictureSize, float2 beside, out float3 facing, out float nearness)
{
    // The depth here says where to look; the depth there says how right that
    // was, and where to look again. Three looks settle on the surface that
    // is seen, on a steep side too, where two still read a spot beside it
    // and lit it as that spot faces.
    const float nearHere =
        uTexture.Sample(uTextureSampler, place.xy + clamp(at, kEdge, 1.0 - kEdge) * pictureSize + beside).a * 2.0 -
        1.0;
    const float2 first = at + place.zw * nearHere;
    const float nearThere =
        uTexture.Sample(uTextureSampler, place.xy + clamp(first, kEdge, 1.0 - kEdge) * pictureSize + beside).a * 2.0 -
        1.0;
    const float2 second = at + place.zw * nearThere;
    const float4 surface =
        uTexture.Sample(uTextureSampler, place.xy + clamp(second, kEdge, 1.0 - kEdge) * pictureSize + beside);
    facing = surface.xyz * 2.0 - 1.0;
    nearness = surface.a * 2.0 - 1.0;
    const float2 moved = at + place.zw * nearness;
    float4 texel = uTexture.Sample(uTextureSampler, place.xy + clamp(moved, kEdge, 1.0 - kEdge) * pictureSize);
    // Off the picture's own edge there is nothing of it.
    if (at.x < 0.0 || at.y < 0.0 || at.x > 1.0 || at.y > 1.0)
    {
        texel.a = 0.0;
    }
    return texel;
}

// One picture's colour and coverage at `at` of it, as it is: for a card that
// is small on the screen, where the depth's shift is under a pixel.
float4 ColourAt(float2 at, float4 place, float2 pictureSize)
{
    float4 texel = uTexture.Sample(uTextureSampler, place.xy + clamp(at, kEdge, 1.0 - kEdge) * pictureSize);
    if (at.x < 0.0 || at.y < 0.0 || at.x > 1.0 || at.y > 1.0)
    {
        texel.a = 0.0;
    }
    return texel;
}

// Which way one picture's surface faces at `at` of it, in the object's own space.
float3 FacingAt(float2 at, float4 place, float2 pictureSize, float2 beside)
{
    return uTexture.Sample(uTextureSampler, place.xy + clamp(at, kEdge, 1.0 - kEdge) * pictureSize + beside).xyz *
               2.0 -
           1.0;
}

float4 CardPixel(Card i)
{
    const float frames = floor(uColor.r * 255.0 + 0.5);
    const float2 beside = uColor.g > 0.5 ? float2(0.0, 0.5) : float2(0.5, 0.0);
    const float2 pictureSize = (1.0 - beside) / frames;

    // Each picture counts for its share and only where it has the object, so
    // one picture's gaps are filled from the others and the card's edge is
    // the object's.
    float3 facing0 = float3(0.0, 0.0, 0.0);
    float3 facing1 = float3(0.0, 0.0, 0.0);
    float3 facing2 = float3(0.0, 0.0, 0.0);
    float3 nearness = float3(0.0, 0.0, 0.0);
    float4 picture0 = float4(0.0, 0.0, 0.0, 0.0);
    float4 picture1 = float4(0.0, 0.0, 0.0, 0.0);
    float4 picture2 = float4(0.0, 0.0, 0.0, 0.0);
    if (uLaidOver != 0)
    {
        // Coming in over its mesh: every texel moved by its depth, so the
        // card lands on the mesh under it.
        picture0 = PictureAt(i.at01.xy, i.place0, pictureSize, beside, facing0, nearness.x);
        if (uVariant == 0)
        {
            picture1 = PictureAt(i.at01.zw, i.place1, pictureSize, beside, facing1, nearness.y);
            picture2 = PictureAt(i.at2Shows.xy, i.place2, pictureSize, beside, facing2, nearness.z);
        }
    }
    else
    {
        // Whole, and small on the screen: the colours alone first, so a
        // pixel the object does not cover is thrown away for one read.
        picture0 = ColourAt(i.at01.xy, i.place0, pictureSize);
        if (uVariant == 0)
        {
            picture1 = ColourAt(i.at01.zw, i.place1, pictureSize);
            picture2 = ColourAt(i.at2Shows.xy, i.place2, pictureSize);
        }
    }
    const float3 counts = i.share * float3(picture0.a, picture1.a, picture2.a);
    const float coverage = counts.x + counts.y + counts.z;
    if (coverage < 0.5)
    {
        discard;
    }
    if (uCasting != 0)
    {
        return float4(0.0, 0.0, 0.0, 1.0);
    }
    float3 colour = (picture0.rgb * counts.x + picture1.rgb * counts.y + picture2.rgb * counts.z) / coverage;

    float3 light = float3(1.0, 1.0, 1.0);
    float3 sheen = float3(0.0, 0.0, 0.0);
    if (uShading != 0)
    {
        if (uLaidOver == 0)
        {
            facing0 = FacingAt(i.at01.xy, i.place0, pictureSize, beside);
            if (uVariant == 0)
            {
                facing1 = FacingAt(i.at01.zw, i.place1, pictureSize, beside);
                facing2 = FacingAt(i.at2Shows.xy, i.place2, pictureSize, beside);
            }
        }
        // Each pixel is lit as the mesh it is a picture of is, whatever the
        // light and however the object is turned. The normal is made unit:
        // where two faces meet at an edge, the picture's texels and the
        // three pictures blend their normals into a shorter one, and a
        // hard-edged mesh would be lit dimmer than it is.
        const float3 blended = facing0 * counts.x + facing1 * counts.y + facing2 * counts.z;
        const float3 own = blended / max(length(blended), 1e-4);
        float3 position = i.position;
        if (uLaidOver != 0)
        {
            // Where the surface is, not the card: shadows fall on the
            // object's own shape, its own among them.
            const float3 pictured = mul((float3x3)uNormalMatrix, Turned(i.turn, own));
            position += i.deep * (dot(nearness, counts) / coverage);
            const float clouds = CloudShadeAt(position);
            float3 open, sun, shaded0, shaded1;
            LightPieces(position, pictured, open, sun, shaded0, shaded1);
            const float2 reach = ShadowsAtUnder(clouds, shaded0, shaded1, position);
            light = min(open + sun * clouds + shaded0 * reach.x + shaded1 * reach.y, 2.0);
        }
        else
        {
            // Whole: the card's two lights and the sky's, from CardVertex,
            // in the object's own space, so the normal is not turned. What
            // faces the first light is on the object's lit side and takes
            // all of it; what it only grazes is as much inside the object,
            // in its own shadow.
            const float3 colour0 = float3(i.lightA.w, i.lightB.xy);
            const float3 toward1 = float3(i.lightB.zw, i.lightC.x);
            const float facing0 = max(dot(own, i.lightA.xyz), 0.0);
            light = lerp(uAmbientGround, uAmbient, dot(own, i.lightD.xyz) * 0.5 + 0.5) +
                    colour0 * (facing0 * lerp(i.lightD.w, 1.0, facing0)) +
                    i.lightC.yzw * max(dot(own, toward1), 0.0);
            light = min(light, 2.0);
        }
        // The weather, from the surface the picture shows.
        if (uWeathered != 0)
        {
            const float2 here = WeatherAt(mul((float3x3)uNormalMatrix, Turned(i.turn, own)), position);
            sheen = uAmbient * here.y;
            light *= WetDarkening();
            colour = WeatheredAlbedo(colour, here.x);
        }
    }

    // The haze over it, then the frame's colour grade, as on every mesh.
    float3 seen = (colour * light + sheen) * (1.0 - i.haze.a) + i.haze.rgb;
    if (uGraded != 0)
    {
        seen = Graded(seen);
    }
    const float opacity = uLaidOver != 0 ? uOpacity * i.at2Shows.z : 1.0;
    return float4(seen * opacity, opacity);
}
