// The Impostor Baker window (Tools > 3D > Impostor Baker): pictures a model
// of the project from all round it and above into an .impostor asset, and
// shows what it baked. An .impostor opened from the Asset Browser shows here
// too. What it bakes is what a Placement's Far Impostor and an Impostor
// component draw.

#ifdef DEKI_EDITOR

#include "ImpostorModelBake.h"
#include "../ImpostorAsset.h"
#include "../ImpostorFrames.h"

#include "deki-3d/MeshAsset.h"

#include <deki-editor/AssetDatabase.h>
#include <deki-editor/AssetPicker.h>
#include <deki-editor/EditorApplication.h>
#include <deki-editor/EditorTexture.h>
#include <deki-editor/EditorTheme.h>
#include <deki-editor/EditorUI.h>
#include <deki-editor/EditorWindow.h>
#include <deki-editor/Localization.h>
#include <deki/LogSystem.h>

#include <algorithm>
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

namespace fs = std::filesystem;

constexpr int kGrids[] = { 8, 16 };
constexpr const char* kGridLabels[] = { "8 x 8", "16 x 16" };
constexpr int kSizes[] = { 32, 64, 128, 256 };
constexpr const char* kSizeLabels[] = { "32", "64", "128", "256" };

class ImpostorBakerWindow : public EditorWindow
{
public:
    ~ImpostorBakerWindow() override { DropPreview(); }

    const char* GetTitle() override { return TrMark("Impostor Baker"); }
    const char* GetMenuPath() override { return "3D/Impostor Baker"; }

    bool CanOpenFile(const char* extension) override { return extension && std::strcmp(extension, ".impostor") == 0; }

    void OpenFile(const char* filePath, const char* /*cachePath*/) override
    {
        const std::string project = EditorApplication::Get().GetProjectPath();
        std::string relative = fs::path(filePath).lexically_relative(project).generic_string();
        m_Path = relative;
        m_Error.clear();
        LoadPreview();
    }

    void OnClose() override { DropPreview(); }

    void OnGUI() override
    {
        auto& ui = EditorUI::Get();
        ui.SetNextWindowSize(420, 640, true);
        if (!ui.Begin(Tr("Impostor Baker"), &m_IsOpen, 0))
        {
            ui.End();
            return;
        }
        const std::string project = EditorApplication::Get().GetProjectPath();

        ui.BeginToolbar();
        const bool canBake = !m_Model.empty() && !project.empty();
        if (ui.ToolbarButton(Tr("Bake"), canBake))
        {
            Bake(project);
        }
        if (ui.ToolbarButton(Tr("Pick Model")))
        {
            std::string none;
            m_Picker.Open("impostorBakerModel", m_Model, AssetFilterType::All, none,
                          Deki3D::MeshAsset::kAssetTypeName);
        }
        ui.EndToolbar();
        std::string picked;
        if (m_Picker.Draw("impostorBakerModel", picked) && !picked.empty())
        {
            const std::string guid = AssetDatabase::AssetPathToGUID(picked);
            m_Model = guid.empty() ? picked : guid;
            m_Path = "assets/impostors/" + fs::path(picked).stem().string() + ".impostor";
            m_Error.clear();
            LoadPreview();
        }

        if (SchematicSectionBegin(Tr("Bake")))
        {
            ui.PropertyRow(Tr("Model"));
            const std::string modelPath = AssetDatabase::GUIDToAssetPath(m_Model);
            ui.ValueText(m_Model.empty() ? Tr("(none)") : fs::path(modelPath).filename().string().c_str());
            ui.PropertyRow(Tr("Pictures"));
            ui.Combo("##grid", &m_Grid, kGridLabels, static_cast<int>(std::size(kGridLabels)));
            ui.PropertyRow(Tr("Picture Size"));
            ui.Combo("##size", &m_Size, kSizeLabels, static_cast<int>(std::size(kSizeLabels)));
            ui.PropertyRow(Tr("Saves To"));
            ui.ValueText(m_Path.empty() ? "-" : m_Path.c_str());
            if (!m_Error.empty())
            {
                ui.Hint(m_Error.c_str());
            }
            else
            {
                ui.Hint(Tr("Pictures of the model from all round it and above, each with which way its surface "
                           "faces, so the game lights them as it lights the model. 16 x 16 pictures turn into each "
                           "other without ghosting; a picture of 64 pixels is enough for an object drawn smaller "
                           "than that. Use it as a Placement kind's Far Impostor, or in an Impostor component."));
            }
            SchematicSectionEnd();
        }

        if (m_Texture != 0 && SchematicSectionBegin(Tr("Pictures")))
        {
            char text[64];
            ui.PropertyRow(Tr("Grid"));
            std::snprintf(text, sizeof(text), "%d x %d", m_Shape.frames, m_Shape.frames);
            ui.ValueText(text);
            ui.PropertyRow(Tr("Picture"));
            std::snprintf(text, sizeof(text), "%d x %d px", m_FrameWidth, m_FrameHeight);
            ui.ValueText(text);
            ui.PropertyRow(Tr("Size"));
            // A GPU target stores the pictures as ETC2, a quarter of the size.
            std::snprintf(text, sizeof(text), "%.1f MB, %.1f MB on a GPU",
                          static_cast<double>(m_Bytes) / (1024.0 * 1024.0),
                          static_cast<double>(m_Bytes) / (4.0 * 1024.0 * 1024.0));
            ui.ValueText(text);
            ui.PropertyRow(Tr("Seen From"));
            ui.SliderFloat("##heading", &m_Heading, -180.0f, 180.0f, "%.0f deg round");
            ui.PropertyRow(Tr("Height"));
            ui.SliderFloat("##elevation", &m_Elevation, -15.0f, 90.0f, "%.0f deg up");
            ui.Checkbox(Tr("Surface"), &m_ShowSurface);
            ui.Hint(Tr("The picture nearest that side, as a far object shows it; Surface shows which way its "
                       "surface faces (colours) instead of its colours."));
            DrawPicture(ui);
            SchematicSectionEnd();
        }
        ui.End();
    }

private:
    void Bake(const std::string& project)
    {
        DekiImpostors::ModelBake bake;
        bake.frames = kGrids[m_Grid];
        bake.pictureSize = kSizes[m_Size];
        bake.path = m_Path;
        m_Error.clear();
        if (!DekiImpostors::BakeModelImpostor(project, m_Model, bake, m_Error))
        {
            DEKI_LOG_WARNING("Impostors: %s", m_Error.c_str());
            return;
        }
        m_Path = bake.path;
        DEKI_LOG_INFO("Impostors: baked %s (%zu KB)", bake.path.c_str(), bake.bytes / 1024);
        LoadPreview();
    }

    void DropPreview()
    {
        EditorTexture::Destroy(m_Texture);
        m_Texture = 0;
    }

    /// Reads the .impostor at m_Path and shows its pictures.
    void LoadPreview()
    {
        DropPreview();
        const std::string project = EditorApplication::Get().GetProjectPath();
        if (m_Path.empty() || project.empty())
        {
            return;
        }
        std::ifstream in(fs::path(project) / m_Path, std::ios::binary);
        const std::vector<uint8_t> file((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
        DekiImpostors::ImpostorFileHeader header{};
        if (file.size() < sizeof(header))
        {
            return;  // not baked yet
        }
        std::memcpy(&header, file.data(), sizeof(header));
        const bool below = header.surface == static_cast<uint8_t>(DekiImpostors::SurfaceLayer::Below);
        const int width = header.frames * header.frameWidth * (below ? 1 : 2);
        const int height = header.frames * header.frameHeight * (below ? 2 : 1);
        if (std::memcmp(header.magic, "DIMP", 4) != 0 ||
            static_cast<Deki3D::TexelFormat>(header.format) != Deki3D::TexelFormat::RGBA8888 ||
            file.size() < sizeof(header) + static_cast<size_t>(width) * height * 4)
        {
            m_Error = Tr("Not an impostor this window can show.");
            return;
        }
        m_Shape.middle = Deki::Vector3(header.middle[0], header.middle[1], header.middle[2]);
        m_Shape.radius = header.radius;
        m_Shape.halfHeight = header.halfHeight;
        m_Shape.lowest = header.lowest;
        m_Shape.frames = header.frames;
        m_FrameWidth = header.frameWidth;
        m_FrameHeight = header.frameHeight;
        m_Width = width;
        m_Height = height;
        m_Below = below;
        m_Bytes = file.size();
        std::vector<uint8_t> pixels(file.begin() + sizeof(header),
                                    file.begin() + static_cast<std::ptrdiff_t>(sizeof(header)) + width * height * 4);
        // The surface's alpha is how near it is: shown with its picture's
        // coverage instead, so both halves have the object's outline.
        const int halfW = below ? width : width / 2;
        const int halfH = below ? height / 2 : height;
        for (int y = 0; y < halfH; ++y)
        {
            for (int x = 0; x < halfW; ++x)
            {
                const size_t picture = (static_cast<size_t>(y) * width + x) * 4;
                const size_t surface =
                    (static_cast<size_t>(below ? y + halfH : y) * width + (below ? x : x + halfW)) * 4;
                pixels[surface + 3] = pixels[picture + 3];
            }
        }
        m_Texture = EditorTexture::CreateRgba(width, height, pixels.data());
    }

    void DrawPicture(EditorUI& ui)
    {
        const float heading = m_Heading * 0.017453293f;
        const float elevation = m_Elevation * 0.017453293f;
        const Deki::Vector3 toward(std::cos(heading) * std::cos(elevation), std::sin(elevation),
                                   std::sin(heading) * std::cos(elevation));
        float gridI = 0.0f;
        float gridJ = 0.0f;
        DekiImpostors::GridPlaceOf(m_Shape, toward, gridI, gridJ);
        const DekiImpostors::ImpostorBlend nearest = DekiImpostors::BlendAt(m_Shape, gridI, gridJ);
        const float pictureW = static_cast<float>(m_FrameWidth) / static_cast<float>(m_Width);
        const float pictureH = static_cast<float>(m_FrameHeight) / static_cast<float>(m_Height);
        float u0 = pictureW * static_cast<float>(nearest.i[0]);
        float v0 = pictureH * static_cast<float>(nearest.j[0]);
        if (m_ShowSurface)
        {
            u0 += m_Below ? 0.0f : 0.5f;
            v0 += m_Below ? 0.5f : 0.0f;
        }
        float availW = 0.0f;
        float availH = 0.0f;
        ui.GetContentRegionAvail(&availW, &availH);
        const float tall = std::min(availW * 0.9f * static_cast<float>(m_FrameHeight) / static_cast<float>(m_FrameWidth),
                                    240.0f * ui.GetDpiScale());
        const float wide = tall * static_cast<float>(m_FrameWidth) / static_cast<float>(m_FrameHeight);
        ui.Spacing();
        const float margin = std::max(availW - wide, 0.0f) * 0.5f;
        ui.Indent(margin);
        ui.Image(m_Texture, wide, tall, u0, v0, u0 + pictureW, v0 + pictureH);
        ui.Unindent(margin);
    }

    AssetPicker m_Picker;
    std::string m_Model;  // GUID
    std::string m_Path;   // project-relative .impostor
    std::string m_Error;
    int m_Grid = 1;  // kGrids
    int m_Size = 1;  // kSizes

    uint32_t m_Texture = 0;
    DekiImpostors::ImpostorShape m_Shape;
    int m_FrameWidth = 0;
    int m_FrameHeight = 0;
    int m_Width = 0;
    int m_Height = 0;
    bool m_Below = false;
    size_t m_Bytes = 0;
    float m_Heading = 0.0f;
    float m_Elevation = 5.0f;
    bool m_ShowSurface = false;
};

}  // namespace

REGISTER_EDITOR_WINDOW(ImpostorBakerWindow, "Impostor Baker", "3D/Impostor Baker")

}  // namespace DekiEditor

#endif  // DEKI_EDITOR
