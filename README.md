# deki-impostors

> **Experimental.** The component's properties and the `.impostor` format
> may change without a migration path. Pin a version if you depend on it.

Far objects drawn as one flat card, for the Deki engine. An **Impostor**
beside a Mesh draws it as a picture of itself while it is small on the
screen: one card where the mesh is hundreds or thousands of triangles.

Part of [Deki Engine](https://github.com/dekiengine/deki-engine). Needs
[deki-3d](https://github.com/dekiengine/deki-3d), which draws the meshes.
[deki-placement](https://github.com/dekiengine/deki-placement) uses it for
its kinds' Far Impostor.

## Using it

Add an **Impostor** to an object that has a **Mesh**. The editor bakes the
pictures from whatever the Mesh draws (a model, a tree grown in code) and
saves them in `assets/impostors`. It bakes again by itself when they are
missing or the mesh changes, or when you press **Bake** in the Inspector.

| Setting | What it does |
|---|---|
| Pictures | The baked `.impostor` asset. |
| Pixels | The mesh draws as its picture while it is fewer pixels across than this. Keep it near the baked size. |
| Blend | Blends the three pictures nearest the line of sight, so one turns into the next. Off, only the nearest is drawn: a third of the work a pixel on a small GPU. |
| Shader | `shaders/impostor.shader` from this package, or your own copy. |
| Frames | Pictures to a side of the grid: 4, 8 or 16. 16 is 256 pictures from all round and above. |
| Picture Size | Pixels across each picture, a power of two from 16 to 256. |

**Tools > 3D > Impostor Baker** bakes a model with no object in the scene,
into `assets/impostors/<model>.impostor`, and shows the picture a far object
shows from any side and height. The `bake_impostor` CLI tool does the same
from a script, and other packages' editors call `BakeModelImpostor`
(`editor/ImpostorModelBake.h`).

## How it works

Each picture keeps which way the surface faces, so a GPU lights every pixel
of the card as it lights the mesh, and cards cast shadows. The vertex shader
places the card and turns it to the eye, so a batch of cards costs the CPU
nothing a frame. Pictures have mipmaps, so far cards neither flicker nor
fade. On the Anbernic RG40XX H a meadow of cards is within 1 to 2% of the
whole trees' brightness.

The software rasteriser draws the one nearest picture, lit as a whole.

## Community

Questions, ideas and what you made with Deki: [the Deki Discord](https://dekiengine.com/discord/).

## License

Apache 2.0. See [LICENSE](LICENSE).
