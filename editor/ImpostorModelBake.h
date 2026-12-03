#pragma once

// Pictures of a model of the project, baked into an .impostor asset: what the
// Impostor Baker window, the bake_impostor tool and other packages' editors
// (a Placement's Far Impostor) bake with.

#ifdef DEKI_EDITOR

#include "../DekiImpostorsAPI.h"

#include <cstddef>
#include <string>

namespace DekiImpostors
{

struct ModelBake
{
    int frames = 16;       // pictures to a side of the grid: 4, 8 or 16
    int pictureSize = 64;  // pixels along a picture's longer side: a power of two, 16 to 256
    // Project-relative .impostor path. Empty: assets/impostors/<model name>.impostor,
    // and set to it.
    std::string path;

    // What the bake made.
    std::string guid;
    size_t bytes = 0;
    int pictureWidth = 0;
    int pictureHeight = 0;
};

/// Pictures `model` (its GUID or project path) from every direction of the
/// grid and saves them, baking over the file there. False, with why in
/// `error`, when it could not.
DEKI_IMPOSTORS_API bool BakeModelImpostor(const std::string& projectPath, const std::string& model, ModelBake& bake,
                                          std::string& error);

}  // namespace DekiImpostors

#endif  // DEKI_EDITOR
