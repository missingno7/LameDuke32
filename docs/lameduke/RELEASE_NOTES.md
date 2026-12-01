# LameDuke32 initial release

Play the December 30, 1994 Duke Nukem 3D prototype on Windows and Linux.
Extract the LameDuke32 package and point it at your original prototype
files. See the [installation and controls guide](../../README.md#lameduke32).

## Highlights

- Modern menus, rebindable controls, controller support, mouse aim, and
  Caps Lock autorun. Choose Classic software rendering or Polymost OpenGL,
  with interpolation and optional uncapped rendering.
- Play the original levels and demos with their lava, reflections,
  cameras, heightmaps, and palettes. Use native saves, F6 quicksave,
  F9 quickload, and level-entry autosaves.
- Play user maps, add DEF texture replacements, and edit v4 and v5 maps
  with the included LameMapster32 editor and its heightmap tools.

## Known limitations

- Supply the original prototype data separately. The game supports
  single-player and native saves. Original DOS saves and multiplayer
  are unsupported.
- Linux starts directly from the command line. The packaged Linux build
  uses Ubuntu's shared libraries. Build from source if your distribution
  provides different library versions.

## Validation

Windows canonical replay and the world invariant pass all 83 recordings in debug and release. Classic matches the eight shipped demos exactly, and Polymost passes all 83 appearance checks.
The live differential passes 69 observations. Frontend, save, framebuffer, v4/v5 round-trip, and both renderer smoke checks also pass.
