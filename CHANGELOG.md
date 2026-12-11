# Changelog

Notable changes to `deki-impostors`. Engine and editor changes are in the
[engine changelog](https://github.com/dekiengine/deki-engine/blob/master/CHANGELOG.md).

## Unreleased

### Changed
- Code moved off C idioms, with no change in behaviour: `[[maybe_unused]]` in
  place of `(void)x`, `()` in place of `(void)` in parameter lists, `a != b`
  in place of `!(a == b)`, `std::unique_ptr` in place of `delete` on each
  error path.

## 0.50.0

### Added
- **Impostors, a package of their own** (they were in deki-3d): an
  **Impostor** beside a Mesh draws it as one card, a picture of it from the
  side it is seen from, while it is small on the screen. The pictures are
  baked into an `.impostor` asset, from all round the mesh and above, each
  with which way its surface faces, so the GPU lights every pixel as it
  lights the mesh. The card is placed and turned to the eye in the vertex
  shader, so cards in one batch cost no work on the CPU.
- **The Impostor Baker window** (Tools > 3D > Impostor Baker): Pick Model,
  then Bake pictures it into `assets/impostors/<model>.impostor`, with 8 x 8
  or 16 x 16 pictures of 32 to 256 pixels. It shows the picture a far object
  shows from a side and height you set, or which way its surface faces, and
  the asset's size, on the desktop and on a GPU. An `.impostor` opened from
  the Asset Browser shows there too.
- **`bake_impostor` takes a model**: `model` (its GUID or project path)
  bakes it with no object in the scene. Other packages' editors bake with
  `BakeModelImpostor` (`editor/ImpostorModelBake.h`); a Placement's Far
  Impostor does.

### Changed
- **A card in shadow keeps its lit side**: where a shadow-casting light
  falls on a card, each pixel takes the light by how it faces it: what
  faces the light is on the object's lit side and gets all of it, what it
  only grazes is as much inside the object, in its own shadow. A tree's
  tiers stay bright on top and dark under, as its mesh's are. One share of
  the shadow for the whole card (0.4 of the lit side's) left near cards
  flat and dark beside their meshes: trees on the RG40XX H kept 69% of
  their brightness under the sun's shadows where their meshes kept 85%.
  The light is still worked out once for the card; a pixel pays one
  multiply more.
- **Cards cast shadows**: a card drawn into a shadow map stands nearer the
  light by the map's bias (what deki-3d's lift left of it) and half its
  object, so it shades its own middle and the ground round it as the
  object does. Through the object's middle, the bias of the sun's far map
  (3.6 m) lifted a far tree out of its own shadow, lighting it whole, and
  left the ground under it unshaded.
- **Pictures with mipmaps**: a build keeps each picture at every size down
  to 4 texels across, and a card reads the one its own size. Far cards
  flickered in colour as the eye moved, and thinned out until they were
  gone. A smaller level keeps as much of the object showing as the whole
  picture does, and its colour is the average of the object's texels only,
  so a far tree neither darkens nor fades. A build re-exports impostors.
- **A card's shadow is read on its lit side**: a whole card is lit once, at
  its middle, which for a tree lies inside its crown, so the card was 4 to
  6% darker than the tree up close. The sun's shadow is now read part of
  the way out of the object towards the sun, and the cards of a meadow of
  trees are within 2% of the whole trees up close, within about 1% far off.
