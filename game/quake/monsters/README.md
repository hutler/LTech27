# Episode enemy models

The four GLBs contain meshes, skin weights, textures and animations adapted from
[LibreQuake](https://github.com/lavenderdotpet/LibreQuake/tree/b8a85baa94629a5acf5f1b81aa61a1eb3f39812f/lq1/progs/src).
The accompanying COPYING and CREDITS apply to these assets.

The episode cook imports the GLBs with Wicked Editor. To regenerate them from the
pinned Blender scenes, run the command in tools/quake_assets/bake_monsters.py.
The exporter samples the evaluated constraints at the original 10 Hz pose times.
The client interpolates the bone tracks between those samples.
