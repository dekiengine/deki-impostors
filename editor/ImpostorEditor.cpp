// Impostors in the editor: the .impostor asset type; the bake, which pictures
// an object's mesh and saves the pictures in the project; and what starts it:
// the editor by itself whenever an Impostor's pictures are missing or its mesh
// changed, Bake in the Impostor's Inspector, and the `bake_impostor` tool.
//
// An .impostor file is already what the device reads (ImpostorAsset.h), so
// it needs no compiling: it is copied into the asset cache as it is.

#ifdef DEKI_EDITOR

#include "ImpostorBaker.h"
#include "../ImpostorComponent.h"
#include "deki-3d/MeshAsset.h"
#include "deki-3d/MeshComponent.h"
#include "ImpostorModelBake.h"
#include "../ImpostorAsset.h"
#include "deki-3d/Mesh3DBackend.h"

#include "deki-rendering/Etc2.h"
#include "deki-rendering/editor/Etc2Encoder.h"

#include <deki-editor/AssetDatabase.h>
#include <deki-editor/AssetPipeline.h>
#include <deki-editor/AssetTypeRegistry.h>
#include <deki-editor/CliTool.h>
#include <deki-editor/CommandHistory.h>
#include <deki-editor/CustomEditor.h>
#include <deki-editor/EditorApplication.h>
#include <deki-editor/EditorExtension.h>
#include <deki-editor/EditorRegistry.h>
#include <deki-editor/EditorUI.h>
#include <deki-editor/build/PlatformConfig.h>
#include <deki-editor/Localization.h>
#include <deki/LogSystem.h>
#include <deki/assets/AssetManager.h>
#include <deki/Object.h>
#include <deki/Scene.h>
#include <nlohmann/json.hpp>

#include <algorithm>
#include <cctype>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>

namespace DekiEditor
{
namespace
{
using json = nlohmann::json;
namespace fs = std::filesystem;

class ImpostorAssetType : public AssetTypeEditor
{
public:
    const char* GetTypeName() const override { return DekiImpostors::ImpostorAsset::kAssetTypeName; }
    const char* GetDisplayName() const override { return TrMark("Impostor"); }
    std::vector<std::string> GetExtensions() const override { return { ".impostor" }; }
};

REGISTER_EDITOR(ImpostorAssetType)

/// Multiplies two 0xAABBGGRR colours channel by channel.
uint32_t MultiplyTint(uint32_t a, uint32_t b)
{
    uint32_t out = 0;
    for (int shift = 0; shift < 32; shift += 8)
    {
        const uint32_t channel = (((a >> shift) & 0xFF) * ((b >> shift) & 0xFF) + 127) / 255;
        out |= (channel & 0xFF) << shift;
    }
    return out;
}

/// The materials `mesh` draws with, as the pass builds them, less the
/// shading: a picture is taken unlit.
std::vector<Deki3D::Material3D> MaterialsOf(const Deki3D::MeshComponent& mesh)
{
    std::vector<Deki3D::Material3D> materials;
    uint16_t sourceCount = 0;
    const Deki3D::Material3D* source = mesh.SourceMaterials(sourceCount);
    const Deki3D::MeshAsset* asset = mesh.Asset();
    if (source && sourceCount > 0)
    {
        materials.assign(source, source + sourceCount);
    }
    else if (asset && asset->MaterialCount() > 0)
    {
        materials.assign(asset->Materials(), asset->Materials() + asset->MaterialCount());
    }
    else
    {
        materials.emplace_back();
    }
    const uint32_t tint = mesh.tintColor.ToABGR8888();
    for (Deki3D::Material3D& material : materials)
    {
        material.tint = MultiplyTint(material.tint, tint);
        material.doubleSided = material.doubleSided || mesh.doubleSided;
    }
    return materials;
}

/// A file name from an object's name: its letters and digits, the rest as underscores.
std::string FileNameFor(const std::string& objectName)
{
    std::string name;
    for (const char c : objectName)
    {
        name += std::isalnum(static_cast<unsigned char>(c)) || c == '-' ? c : '_';
    }
    return name.empty() ? "impostor" : name;
}

/// One step of FNV-1a over `bytes`.
uint32_t Stamp(uint32_t stamp, const void* data, size_t bytes)
{
    const auto* p = static_cast<const uint8_t*>(data);
    for (size_t i = 0; i < bytes; ++i)
    {
        stamp = (stamp ^ p[i]) * 16777619u;
    }
    return stamp;
}

template <typename T>
uint32_t StampValue(uint32_t stamp, const T& value)
{
    return Stamp(stamp, &value, sizeof(value));
}

/// A stamp of what a bake would picture: the mesh as it draws, its
/// materials, and the picture count and size. Never 0, which means unbaked.
uint32_t StampOf(const Deki3D::Mesh3D& geometry, const std::vector<Deki3D::Material3D>& materials, int frames,
                 int pictureSize)
{
    uint32_t stamp = 2166136261u;
    stamp = Stamp(stamp, geometry.vertices, static_cast<size_t>(geometry.vertexCount) * geometry.layout.stride);
    stamp = Stamp(stamp, geometry.indices, static_cast<size_t>(geometry.indexCount) * geometry.indexBytes);
    for (uint16_t i = 0; i < geometry.submeshCount; ++i)
    {
        stamp = StampValue(stamp, geometry.submeshes[i].firstIndex);
        stamp = StampValue(stamp, geometry.submeshes[i].indexCount);
        stamp = StampValue(stamp, geometry.submeshes[i].materialIndex);
    }
    for (const Deki3D::Material3D& material : materials)
    {
        stamp = StampValue(stamp, material.tint);
        stamp = StampValue(stamp, material.doubleSided);
        stamp = StampValue(stamp, material.alphaTest);
        const uint32_t size =
            material.texture ? (uint32_t{ material.texture->width } << 16) | material.texture->height : 0;
        stamp = StampValue(stamp, size);
    }
    stamp = StampValue(stamp, frames);
    stamp = StampValue(stamp, pictureSize);
    return stamp != 0 ? stamp : 1;
}

/// The mesh an Impostor pictures: as it draws at the size it gives way to its
/// picture, so one that is cheaper when small is pictured as it is then.
const Deki3D::Mesh3D* PicturedMesh(const Deki3D::MeshComponent& mesh, const DekiImpostors::ImpostorComponent* impostor)
{
    return impostor ? mesh.ResolveAt(impostor->pixels) : mesh.Resolve();
}

/// Whether an Impostor's pictures are a file in the project.
bool HasPictures(const DekiImpostors::ImpostorComponent& impostor)
{
    return impostor.pictures.HasGuid() && !AssetDatabase::GUIDToAssetPath(impostor.pictures.guid).empty();
}

struct BakeRequest
{
    int frames = 0;       // 0: the object's Impostor's, or 16
    int pictureSize = 0;  // 0: the object's Impostor's, or 64
    std::string path;     // project-relative; empty: assets/impostors/<object name>-<stamp>.impostor
    bool software = false;
};

struct BakeOutcome
{
    std::string path;
    std::string guid;
    bool gpu = false;
    int frames = 0;
    int pictureWidth = 0;
    int pictureHeight = 0;
    size_t bytes = 0;
};

/// Pictures `geometry`, drawn with `materials`, and saves the pictures in the
/// project at `relative` (an .impostor path). False, with why in `error`, when
/// it could not.
bool PictureAndSave(const Deki3D::Mesh3D& geometry, const std::vector<Deki3D::Material3D>& materials,
                    const std::string& projectPath, const std::string& relative,
                    const DekiImpostors::ImpostorBakeSettings& settings, bool software, BakeOutcome& outcome,
                    std::string& error)
{
    if (projectPath.empty())
    {
        error = "no project is open";
        return false;
    }
    if (fs::path(relative).is_absolute() || fs::path(relative).extension() != ".impostor")
    {
        error = "path must be project-relative and end in .impostor";
        return false;
    }

    // Through the GPU's backend where there is one: its pictures are the
    // mesh as a GPU build draws it.
    Deki3D::Mesh3DBackend* raster = Deki3D::CreateSoftwareBackend();
    Deki3D::Mesh3DBackend* backend = raster;
    Deki3D::Mesh3DBackend* gpu = nullptr;
#ifdef DEKI_CAPABILITY_OPENGL
    if (!software)
    {
        gpu = Deki3D::CreateGpuBackend();
        backend = gpu ? gpu : backend;
    }
#else
    (void)software;
#endif
    DekiImpostors::BakedImpostor baked;
    const bool pictured = DekiImpostors::BakeImpostor(*backend, geometry, materials.data(),
                                                      static_cast<uint16_t>(materials.size()), settings, baked, error);
#ifdef DEKI_CAPABILITY_OPENGL
    if (gpu)
    {
        Deki3D::DestroyGpuBackend(gpu);
    }
#endif
    Deki3D::DestroySoftwareBackend(raster);
    if (!pictured)
    {
        return false;
    }

    const fs::path absolute = fs::path(projectPath) / relative;
    std::error_code ec;
    fs::create_directories(absolute.parent_path(), ec);
    const std::vector<uint8_t> file = DekiImpostors::EncodeImpostorFile(baked);
    {
        std::ofstream out(absolute, std::ios::binary | std::ios::trunc);
        out.write(reinterpret_cast<const char*>(file.data()), static_cast<std::streamsize>(file.size()));
        if (!out)
        {
            error = "could not write '" + relative + "'";
            return false;
        }
    }
    AssetDatabase::ImportAsset(relative);
    // Pictures baked over old ones are read again.
    EditorApplication::Get().RequestAssetInvalidation();
    const std::string guid = AssetDatabase::AssetPathToGUID(relative);
    if (guid.empty())
    {
        error = "'" + relative + "' was written but not imported";
        return false;
    }
    // A reference that found nothing before the pictures existed looks again.
    if (auto* assets = Deki::AssetManager::Get())
    {
        assets->AdvanceEpoch();
    }
    outcome.path = relative;
    outcome.guid = guid;
    outcome.gpu = gpu != nullptr;
    outcome.frames = baked.shape.frames;
    outcome.pictureWidth = baked.frameWidth;
    outcome.pictureHeight = baked.frameHeight;
    outcome.bytes = file.size();
    return true;
}

/// Pictures what `object`'s Mesh draws and saves the pictures in the
/// project; an Impostor on the object gets them, and the stamp of what they
/// show. False, with why in `error`, when it could not.
bool BakeObject(Deki::Object& object, const std::string& projectPath, const BakeRequest& request, BakeOutcome& outcome,
                std::string& error)
{
    const Deki3D::MeshComponent* mesh = object.GetComponent<Deki3D::MeshComponent>();
    if (!mesh)
    {
        error = "'" + object.GetName() + "' has no Mesh to picture";
        return false;
    }
    DekiImpostors::ImpostorComponent* impostor = object.GetComponent<DekiImpostors::ImpostorComponent>();
    const Deki3D::Mesh3D* geometry = PicturedMesh(*mesh, impostor);
    if (!geometry)
    {
        error = "the Mesh of '" + object.GetName() + "' has nothing to draw yet";
        return false;
    }
    DekiImpostors::ImpostorBakeSettings settings;
    settings.frames = request.frames > 0 ? request.frames : (impostor ? impostor->frames : settings.frames);
    settings.frameSize = request.pictureSize > 0 ? request.pictureSize : (impostor ? impostor->pictureSize : 64);
    const std::vector<Deki3D::Material3D> materials = MaterialsOf(*mesh);

    // Named by what it shows as well as whose it is: pictures of another mesh
    // never overwrite these, which other objects, here or in other scenes,
    // may show.
    const uint32_t stamp = StampOf(*geometry, materials, settings.frames, settings.frameSize);
    char stampText[12];
    std::snprintf(stampText, sizeof(stampText), "-%08x", stamp);
    const std::string relative = request.path.empty()
                                     ? "assets/impostors/" + FileNameFor(object.GetName()) + stampText + ".impostor"
                                     : request.path;
    if (!PictureAndSave(*geometry, materials, projectPath, relative, settings, request.software, outcome, error))
    {
        return false;
    }
    if (impostor)
    {
        impostor->pictures = Deki::AssetRef<DekiImpostors::ImpostorAsset>{};
        impostor->pictures.guid = outcome.guid;
        impostor->bakedFrom = static_cast<int32_t>(stamp);
    }
    return true;
}

/// Pictures a model of the project, by its GUID or path, and saves the
/// pictures in the project. False, with why in `error`, when it could not.
bool BakeModel(const std::string& model, const std::string& projectPath, const BakeRequest& request,
               BakeOutcome& outcome, std::string& error)
{
    std::string guid = model;
    std::string modelPath = AssetDatabase::GUIDToAssetPath(model);
    if (modelPath.empty())
    {
        guid = AssetDatabase::AssetPathToGUID(model);
        modelPath = model;
    }
    Deki::AssetRef<Deki3D::MeshAsset> asset;
    asset.guid = guid;
    const Deki3D::MeshAsset* loaded = guid.empty() ? nullptr : asset.Get();
    if (!loaded || !loaded->Valid() || loaded->View().submeshCount == 0)
    {
        error = "'" + model + "' is not a model of the project";
        return false;
    }
    std::vector<Deki3D::Material3D> materials(loaded->Materials(), loaded->Materials() + loaded->MaterialCount());
    if (materials.empty())
    {
        materials.emplace_back();
    }
    DekiImpostors::ImpostorBakeSettings settings;
    settings.frames = request.frames > 0 ? request.frames : settings.frames;
    settings.frameSize = request.pictureSize > 0 ? request.pictureSize : settings.frameSize;
    // One file a model, baked over as the model changes: every placement and
    // object that shows it gets the new pictures.
    const std::string relative = request.path.empty() ? "assets/impostors/" +
                                                             FileNameFor(fs::path(modelPath).stem().string()) +
                                                             ".impostor"
                                                       : request.path;
    return PictureAndSave(loaded->View(), materials, projectPath, relative, settings, request.software, outcome, error);
}

/// Calls `visit` with every Impostor in the scene, children's too.
template <typename F>
void ForEachImpostor(Deki::Scene& scene, F&& visit)
{
    std::vector<Deki::Object*> pending(scene.GetObjects().begin(), scene.GetObjects().end());
    while (!pending.empty())
    {
        Deki::Object* object = pending.back();
        pending.pop_back();
        if (!object)
        {
            continue;
        }
        if (auto* impostor = object->GetComponent<DekiImpostors::ImpostorComponent>())
        {
            visit(*impostor);
        }
        for (Deki::Object* child : object->GetChildren())
        {
            pending.push_back(child);
        }
    }
}

class BakeImpostorTool : public CliTool
{
public:
    const char* GetToolName() const override { return "bake_impostor"; }
    const char* GetToolDescription() const override
    {
        return "Bake an impostor now: pictures of an object's Mesh, or of a model of the project, taken from all "
               "round it and above, saved as an .impostor asset. The editor also bakes an Impostor component by "
               "itself whenever its pictures are missing or its mesh changed; this bakes at once, or with other "
               "settings. An Impostor component on the object gives the picture count and size and gets the "
               "pictures assigned. A model's pictures (for a Placement's Far Impostor) go to "
               "assets/impostors/<model name>.impostor. Returns the asset's path and GUID.";
    }
    const char* GetInputSchema() const override
    {
        return R"json({"type":"object","properties":{
            "object_id":{"type":"integer","description":"The object, which has a Mesh. Or give model"},
            "model":{"type":"string","description":"A model of the project, its GUID or path, in place of an object"},
            "path":{"type":"string","description":"Where to save, project-relative. Default: assets/impostors/<object name>-<stamp of what it shows>.impostor"},
            "frames":{"type":"integer","description":"Pictures to a side of the grid: 4, 8 or 16. Default: the object's Impostor, or 16"},
            "picture_size":{"type":"integer","description":"Pixels across each picture, a power of two from 16 to 256. Default: the object's Impostor, or 64"},
            "renderer":{"type":"string","enum":["gpu","software"],"description":"What draws the pictures. Default: gpu where the editor has one, the pictures a GPU build's meshes match; software gives the pictures a build without a GPU matches"}}})json";
    }

    bool Run(const CliToolContext& context, const std::string& argsJson, std::string& resultJson,
             std::string& error) override
    {
        const json args = json::parse(argsJson, nullptr, /*allow_exceptions=*/false);
        BakeRequest request;
        request.frames = args.is_object() ? args.value("frames", 0) : 0;
        request.pictureSize = args.is_object() ? args.value("picture_size", 0) : 0;
        request.path = args.is_object() ? args.value("path", std::string()) : std::string();
        request.software = args.is_object() && args.value("renderer", std::string("gpu")) == "software";
        BakeOutcome outcome;
        if (args.is_object() && args.contains("model") && args["model"].is_string())
        {
            if (!BakeModel(args["model"].get<std::string>(), context.projectPath, request, outcome, error))
            {
                return false;
            }
            resultJson = OutcomeJson(outcome, false).dump();
            return true;
        }
        if (!args.is_object() || !args.contains("object_id") || !args["object_id"].is_number_integer())
        {
            error = "needs an integer object_id, or a model";
            return false;
        }
        Deki::Scene* scene = EditorApplication::Get().GetActiveScene();
        if (context.projectPath.empty() || !scene)
        {
            error = "no scene is open";
            return false;
        }
        Deki::Object* object = scene->FindDekiObject(args["object_id"].get<uint32_t>());
        if (!object)
        {
            error = "no object has that id";
            return false;
        }
        if (!BakeObject(*object, context.projectPath, request, outcome, error))
        {
            return false;
        }
        resultJson =
            OutcomeJson(outcome, object->GetComponent<DekiImpostors::ImpostorComponent>() != nullptr).dump();
        return true;
    }

private:
    static json OutcomeJson(const BakeOutcome& outcome, bool assigned)
    {
        return json{ { "path", outcome.path },
                     { "guid", outcome.guid },
                     { "assigned", assigned },
                     { "renderer", outcome.gpu ? "gpu" : "software" },
                     { "frames", outcome.frames },
                     { "picture_width", outcome.pictureWidth },
                     { "picture_height", outcome.pictureHeight },
                     { "bytes", outcome.bytes } };
    }
};

REGISTER_EDITOR(BakeImpostorTool)

/// The Impostor's Inspector, with Bake, and what bakes it by itself: whenever
/// its pictures are missing or show another mesh, once the mesh has stayed
/// the same for a moment, so a tree being shaped is not baked at every step.
/// An object whose mesh another Impostor already pictured takes its pictures.
class ImpostorCustomEditor : public CustomEditor
{
public:
    const char* GetComponentName() const override { return "ImpostorComponent"; }

    void OnEditorUpdate(Deki::Component* comp) override
    {
        auto* impostor = static_cast<DekiImpostors::ImpostorComponent*>(comp);
        Deki::Object* object = impostor ? impostor->GetOwner() : nullptr;
        const Deki3D::MeshComponent* mesh = object ? object->GetComponent<Deki3D::MeshComponent>() : nullptr;
        const Deki3D::Mesh3D* geometry = mesh ? PicturedMesh(*mesh, impostor) : nullptr;
        if (!geometry)
        {
            m_Stamp = 0;
            return;
        }
        Look look;
        look.geometry = geometry;
        look.revision = geometry->revision;
        look.indexCount = geometry->indexCount;
        look.frames = impostor->frames;
        look.pictureSize = impostor->pictureSize;
        look.tint = mesh->tintColor.ToABGR8888();
        look.doubleSided = mesh->doubleSided;
        const Clock::time_point now = Clock::now();
        if (!(look == m_Look) || m_Stamp == 0)
        {
            m_Look = look;
            m_Stamp = StampOf(*geometry, MaterialsOf(*mesh), impostor->frames, impostor->pictureSize);
            m_ChangedAt = now;
            m_Error.clear();
        }
        if (Current(*impostor) || !m_Error.empty() || now - m_ChangedAt < std::chrono::seconds(1))
        {
            return;
        }
        Bake(*impostor, *object, /*reuse=*/true);
    }

    bool WantsInspectorOverride(Deki::Component*) override { return true; }

    void OnInspectorGUI(Deki::Component* comp) override
    {
        auto* impostor = static_cast<DekiImpostors::ImpostorComponent*>(comp);
        Deki::Object* object = impostor ? impostor->GetOwner() : nullptr;
        if (!object)
        {
            return;
        }
        auto& ui = EditorUI::Get();
        ui.PropertyField("pictures");
        ui.PropertyField("pixels");
        ui.PropertyField("blend");
        ui.PropertyField("shader");
        ui.PropertyField("frames");
        ui.PropertyField("pictureSize");
        ui.Spacing();
        if (ui.ActionButton(TrLabel("Bake")))
        {
            Bake(*impostor, *object, /*reuse=*/false);
        }
        if (!m_Error.empty())
        {
            ui.Hint(m_Error.c_str());
        }
        else if (!object->GetComponent<Deki3D::MeshComponent>())
        {
            ui.Hint(Tr("Needs a Mesh on the same object."));
        }
        else if (Current(*impostor))
        {
            ui.Hint(Tr("The pictures show the mesh as it is."));
        }
        else
        {
            ui.Hint(Tr("Bakes by itself once the mesh stops changing."));
        }
    }

private:
    using Clock = std::chrono::steady_clock;

    /// What is looked at every frame to see whether the mesh changed, before
    /// stamping all of it.
    struct Look
    {
        const Deki3D::Mesh3D* geometry = nullptr;
        uint32_t revision = 0;
        uint32_t indexCount = 0;
        int32_t frames = 0;
        int32_t pictureSize = 0;
        uint32_t tint = 0;
        bool doubleSided = false;

        bool operator==(const Look&) const = default;
    };

    bool Current(const DekiImpostors::ImpostorComponent& impostor) const
    {
        return m_Stamp != 0 && static_cast<uint32_t>(impostor.bakedFrom) == m_Stamp && HasPictures(impostor);
    }

    void Bake(DekiImpostors::ImpostorComponent& impostor, Deki::Object& object, bool reuse)
    {
        m_Error.clear();
        Deki::Scene* scene = EditorApplication::Get().GetActiveScene();
        if (reuse && scene && m_Stamp != 0)
        {
            // Another object with the same mesh: its pictures are these.
            const DekiImpostors::ImpostorComponent* same = nullptr;
            ForEachImpostor(*scene,
                            [&](const DekiImpostors::ImpostorComponent& other)
                            {
                                if (!same && &other != &impostor && static_cast<uint32_t>(other.bakedFrom) == m_Stamp &&
                                    HasPictures(other))
                                {
                                    same = &other;
                                }
                            });
            if (same)
            {
                impostor.pictures = same->pictures;
                impostor.bakedFrom = same->bakedFrom;
                CommandHistory::Instance().MarkDirty();
                return;
            }
        }
        BakeOutcome outcome;
        if (BakeObject(object, EditorApplication::Get().GetProjectPath(), BakeRequest{}, outcome, m_Error))
        {
            m_Error.clear();
            m_Stamp = static_cast<uint32_t>(impostor.bakedFrom);
            CommandHistory::Instance().MarkDirty();
            DEKI_LOG_INFO("Impostors: baked the impostor of '%s' into %s", object.GetName().c_str(), outcome.path.c_str());
        }
        else
        {
            DEKI_LOG_WARNING("Impostors: the impostor of '%s' was not baked: %s", object.GetName().c_str(),
                             m_Error.c_str());
        }
    }

    Look m_Look;
    uint32_t m_Stamp = 0;
    Clock::time_point m_ChangedAt;
    std::string m_Error;
};

REGISTER_EDITOR(ImpostorCustomEditor)

/// How much of a picture the object covers is kept at every level: a texel
/// shows where its coverage is at least this (the card's pixel stage).
constexpr int kShowsFrom = 128;

/// The next mipmap level of the pictures and the surface beside them, `w` x
/// `h` texels each, every picture of `frameW` x `frameH` on its own (a
/// level's texel never takes from another picture). A colour is the average
/// of the texels the object covers, so the empty ones round it do not darken
/// it; which way the surface faces and how near it is, likewise, the facing
/// made unit again. Each picture's coverage is then scaled so as much of it
/// shows as in `wholeShows` (its share at the first level): a small object
/// would otherwise thin out and vanish level by level.
void NextLevel(std::vector<uint8_t>& colour, std::vector<uint8_t>& surface, int w, int h, int frameW, int frameH,
               const std::vector<float>& wholeShows)
{
    const int nw = w / 2;
    const int nh = h / 2;
    std::vector<uint8_t> nextColour(static_cast<size_t>(nw) * nh * 4);
    std::vector<uint8_t> nextSurface(nextColour.size());
    for (int y = 0; y < nh; ++y)
    {
        for (int x = 0; x < nw; ++x)
        {
            float rgb[3] = {}, plain[3] = {}, facing[3] = {}, plainFacing[3] = {};
            float depth = 0.0f, plainDepth = 0.0f, covered = 0.0f;
            for (int t = 0; t < 4; ++t)
            {
                const size_t at = (static_cast<size_t>(y * 2 + t / 2) * w + (x * 2 + t % 2)) * 4;
                const float a = colour[at + 3] / 255.0f;
                for (int c = 0; c < 3; ++c)
                {
                    rgb[c] += colour[at + c] * a;
                    plain[c] += colour[at + c];
                    facing[c] += (surface[at + c] / 127.5f - 1.0f) * a;
                    plainFacing[c] += surface[at + c] / 127.5f - 1.0f;
                }
                depth += surface[at + 3] * a;
                plainDepth += surface[at + 3];
                covered += a;
            }
            const bool any = covered > 0.0f;
            float length = 0.0f;
            for (int c = 0; c < 3; ++c)
            {
                facing[c] = any ? facing[c] : plainFacing[c];
                length += facing[c] * facing[c];
            }
            length = std::sqrt(length);
            const size_t to = (static_cast<size_t>(y) * nw + x) * 4;
            for (int c = 0; c < 3; ++c)
            {
                nextColour[to + c] = static_cast<uint8_t>(std::lround(any ? rgb[c] / covered : plain[c] / 4.0f));
                const float unit = length > 1e-4f ? facing[c] / length : 0.0f;
                nextSurface[to + c] = static_cast<uint8_t>(std::clamp(std::lround((unit + 1.0f) * 127.5f), 0L, 255L));
            }
            nextColour[to + 3] = static_cast<uint8_t>(std::lround(covered * 255.0f / 4.0f));
            nextSurface[to + 3] = static_cast<uint8_t>(std::lround(any ? depth / covered : plainDepth / 4.0f));
        }
    }
    // Each picture's coverage scaled to show as much as it did.
    const int fw = frameW / 2;
    const int fh = frameH / 2;
    const int across = nw / fw;
    for (int f = 0; f < static_cast<int>(wholeShows.size()); ++f)
    {
        const int x0 = (f % across) * fw;
        const int y0 = (f / across) * fh;
        auto shows = [&](float scale)
        {
            int count = 0;
            for (int y = y0; y < y0 + fh; ++y)
            {
                for (int x = x0; x < x0 + fw; ++x)
                {
                    count += nextColour[(static_cast<size_t>(y) * nw + x) * 4 + 3] * scale >= kShowsFrom ? 1 : 0;
                }
            }
            return static_cast<float>(count) / static_cast<float>(fw * fh);
        };
        float low = 0.0f;
        float high = 8.0f;
        for (int step = 0; step < 16; ++step)
        {
            const float mid = (low + high) * 0.5f;
            (shows(mid) < wholeShows[static_cast<size_t>(f)] ? low : high) = mid;
        }
        for (int y = y0; y < y0 + fh; ++y)
        {
            for (int x = x0; x < x0 + fw; ++x)
            {
                uint8_t& a = nextColour[(static_cast<size_t>(y) * nw + x) * 4 + 3];
                a = static_cast<uint8_t>(std::min(255L, std::lround(a * high)));
            }
        }
    }
    colour.swap(nextColour);
    surface.swap(nextSurface);
}

/// An impostor the way a target stores it: for one with OpenGL its pictures
/// compressed to ETC2 (a quarter the size of RGBA8888 and read as fast by its
/// GPU, deki-rendering's Etc2.h), with mipmap levels down to pictures 4
/// texels across, so a far object is drawn from a picture its own size and
/// does not shimmer or thin out as it moves; as they are for any other.
bool EncodeImpostorForTarget(const AssetExportContext& ctx)
{
    std::ifstream in(ctx.absolutePath, std::ios::binary);
    std::vector<uint8_t> file((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    DekiImpostors::ImpostorFileHeader header{};
    const bool parsed = file.size() >= sizeof(header);
    if (parsed)
    {
        std::memcpy(&header, file.data(), sizeof(header));
    }
    const PlatformConfig* platform =
        ctx.target.platformId.empty() ? nullptr : PlatformRegistry::Instance().GetPlatform(ctx.target.platformId);
    const bool gpu = platform && platform->Capabilities().count("opengl") != 0;
    const bool rgba = parsed && static_cast<Deki3D::TexelFormat>(header.format) == Deki3D::TexelFormat::RGBA8888;
    const uint32_t width = parsed ? static_cast<uint32_t>(header.frames) * header.frameWidth *
                                        (header.surface == static_cast<uint8_t>(DekiImpostors::SurfaceLayer::Right) ? 2u : 1u)
                                  : 0;
    const uint32_t height = parsed ? static_cast<uint32_t>(header.frames) * header.frameHeight *
                                         (header.surface == static_cast<uint8_t>(DekiImpostors::SurfaceLayer::Below) ? 2u : 1u)
                                   : 0;
    const bool whole = parsed && header.pixelBytes == static_cast<uint64_t>(width) * height * 4 &&
                       file.size() >= sizeof(header) + header.pixelBytes;

    std::ofstream out(ctx.outPath, std::ios::binary | std::ios::trunc);
    if (!gpu || !rgba || !whole)
    {
        // As it is: for a target without a GPU, and for a file this does not
        // know how to compress (the loader says what is wrong with it).
        out.write(reinterpret_cast<const char*>(file.data()), static_cast<std::streamsize>(file.size()));
    }
    else
    {
        // The pictures weighed as the eye sees colour; the surface beside them
        // is normals and depth, every channel counting the same. Each half is
        // whole blocks (its sides are powers of two of at least 4), encoded
        // on its own and laid back where it was, a level at a time.
        const uint8_t* pixels = file.data() + sizeof(header);
        const bool right = header.surface == static_cast<uint8_t>(DekiImpostors::SurfaceLayer::Right);
        int halfW = static_cast<int>(right ? width / 2 : width);
        int halfH = static_cast<int>(right ? height : height / 2);
        std::vector<uint8_t> halves[2] = { std::vector<uint8_t>(static_cast<size_t>(halfW) * halfH * 4),
                                           std::vector<uint8_t>(static_cast<size_t>(halfW) * halfH * 4) };
        for (int side = 0; side < 2; ++side)
        {
            for (int y = 0; y < halfH; ++y)
            {
                const int sx = right && side == 1 ? halfW : 0;
                const int sy = !right && side == 1 ? halfH + y : y;
                std::memcpy(halves[side].data() + static_cast<size_t>(y) * halfW * 4,
                            pixels + (static_cast<size_t>(sy) * width + sx) * 4, static_cast<size_t>(halfW) * 4);
            }
        }
        // How much of each picture shows at the first level.
        int frameW = header.frameWidth;
        int frameH = header.frameHeight;
        std::vector<float> wholeShows(static_cast<size_t>(header.frames) * header.frames);
        for (size_t f = 0; f < wholeShows.size(); ++f)
        {
            const int x0 = static_cast<int>(f % header.frames) * frameW;
            const int y0 = static_cast<int>(f / header.frames) * frameH;
            int count = 0;
            for (int y = y0; y < y0 + frameH; ++y)
            {
                for (int x = x0; x < x0 + frameW; ++x)
                {
                    count += halves[0][(static_cast<size_t>(y) * halfW + x) * 4 + 3] >= kShowsFrom ? 1 : 0;
                }
            }
            wholeShows[f] = static_cast<float>(count) / static_cast<float>(frameW * frameH);
        }
        std::vector<uint8_t> blocks;
        int levels = 0;
        for (;;)
        {
            const size_t halfBlocks = DekiRendering::Etc2ImageBytes(DekiRendering::Etc2Format::RGBA8, halfW, halfH);
            std::vector<uint8_t> encoded[2] = { std::vector<uint8_t>(halfBlocks), std::vector<uint8_t>(halfBlocks) };
            for (int side = 0; side < 2; ++side)
            {
                DekiRendering::EncodeEtc2Image(
                    DekiRendering::Etc2Format::RGBA8, halves[side].data(), halfW, halfH, encoded[side].data(),
                    side == 0 ? DekiRendering::Etc2Weights::Eye : DekiRendering::Etc2Weights::Even);
            }
            const size_t first = blocks.size();
            blocks.resize(first + halfBlocks * 2);
            const size_t rowBytes = static_cast<size_t>(halfW / 4) * 16;
            for (int by = 0; by < halfH / 4; ++by)
            {
                for (int side = 0; side < 2; ++side)
                {
                    // Beside: each row of blocks is the pictures' then the surface's.
                    // Below: all the pictures' rows, then all the surface's.
                    const size_t to = right ? (static_cast<size_t>(by) * 2 + side) * rowBytes
                                            : (static_cast<size_t>(side) * (halfH / 4) + by) * rowBytes;
                    std::memcpy(blocks.data() + first + to, encoded[side].data() + static_cast<size_t>(by) * rowBytes,
                                rowBytes);
                }
            }
            ++levels;
            if (frameW < 8 || frameH < 8)
            {
                break;
            }
            NextLevel(halves[0], halves[1], halfW, halfH, frameW, frameH, wholeShows);
            halfW /= 2;
            halfH /= 2;
            frameW /= 2;
            frameH /= 2;
        }
        header.format = static_cast<uint8_t>(Deki3D::TexelFormat::ETC2_RGBA8);
        header.padding[0] = static_cast<uint8_t>(levels);  // mipmap levels
        header.pixelBytes = static_cast<uint32_t>(blocks.size());
        out.write(reinterpret_cast<const char*>(&header), sizeof(header));
        out.write(reinterpret_cast<const char*>(blocks.data()), static_cast<std::streamsize>(blocks.size()));
    }
    if (!out)
    {
        *ctx.error = ctx.relativePath + ": could not be written for " + ctx.target.platformId;
        return false;
    }
    return true;
}

// A static initialiser, as deki-3d's model types' is.
struct ImpostorAssetRegistrar
{
    ImpostorAssetRegistrar()
    {
        AssetTypeRegistry::Instance().RegisterCategory(".impostor", AssetCategory::Data);
        // Into the cache under its GUID, where every asset loads from and a
        // build takes it from.
        AssetPipeline::OnStarted(
            [](AssetPipeline* pipeline)
            {
                pipeline->RegisterExportEncoder(".impostor", EncodeImpostorForTarget);
                pipeline->RegisterCacheHandler(
                    ".impostor",
                    [](const AssetCacheContext& ctx)
                    {
                        if (ctx.hasCachedVersion && ctx.cacheIsFresh)
                        {
                            return AssetCacheResult::Cached;
                        }
                        std::error_code ec;
                        fs::create_directories(fs::path(ctx.cachePath).parent_path(), ec);
                        fs::copy_file(ctx.absolutePath, ctx.cachePath, fs::copy_options::overwrite_existing, ec);
                        if (ec)
                        {
                            DEKI_LOG_WARNING("Impostors: %s could not be copied into the asset cache",
                                             ctx.relativePath.c_str());
                            return AssetCacheResult::NotCached;
                        }
                        return AssetCacheResult::Cached;
                    });
            });
    }
};
static ImpostorAssetRegistrar s_ImpostorAssetRegistrar;

}  // namespace
}  // namespace DekiEditor

namespace DekiImpostors
{

bool BakeModelImpostor(const std::string& projectPath, const std::string& model, ModelBake& bake, std::string& error)
{
    DekiEditor::BakeRequest request;
    request.frames = bake.frames;
    request.pictureSize = bake.pictureSize;
    request.path = bake.path;
    DekiEditor::BakeOutcome outcome;
    if (!DekiEditor::BakeModel(model, projectPath, request, outcome, error))
    {
        return false;
    }
    bake.path = outcome.path;
    bake.guid = outcome.guid;
    bake.bytes = outcome.bytes;
    bake.pictureWidth = outcome.pictureWidth;
    bake.pictureHeight = outcome.pictureHeight;
    return true;
}

}  // namespace DekiImpostors

#endif  // DEKI_EDITOR
