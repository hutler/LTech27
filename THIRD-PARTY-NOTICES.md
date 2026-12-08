# LTech27 licenses and credits

The MIT license in `LICENSE` covers the original LTech27 engine and gameplay code, test-room assets, demo palette, and synthesized footstep and impact sounds.

| Component | Origin and terms |
| --- | --- |
| LTech27 Studio UI | XnWidgets v0.31.0, used under MIT for docking, forms, asset tiles and transform gizmos. [Source and license](https://github.com/hutler/XnWidgets/blob/v0.31.0/LICENSE) |
| XnWidgets | The archived v0.3.0 Windows world editor uses XnWidgets v0.21.0, including xn_gizmo and xn_skins, under the MIT license. Its copyright notice and license are included in `licenses/XnWidgets.txt` in the editor ZIP. [Source and license](https://github.com/hutler/XnWidgets/blob/v0.21.0/LICENSE) |
| Daslang 0.6.5 for gameplay and editor scripting | BSD 3-Clause. Studio automation, Room and LibreQuake builds copy the compiler and runtime DLLs, standard script library, upstream license and dependency notices into the build output. [Upstream release](https://github.com/GaijinEntertainment/daScript/releases/tag/v0.6.5) · [License](https://github.com/GaijinEntertainment/daScript/blob/v0.6.5/LICENSE) |
| LibreQuake map, models, textures, sprites, HUD, sounds and music | The demo uses *Baseless Base Banter* (`lq_e0m1`) and artwork from LibreQuake v0.09-beta. The cooked scenes and Strata textures use the same artwork. The project supplies BSD 3-Clause terms and contributor credits, including notices for incorporated Freedoom resources. [Release](https://github.com/lavenderdotpet/LibreQuake/releases/tag/v0.09-beta) · [License and credits](game/librequake/licenses/) · [Asset manifest](game/librequake/sources.json) |
| Four skeletal enemy models | The soldier, dog, ogre and shambler were adapted from the LibreQuake Blender scenes and skins at commit `b8a85baa94629a5acf5f1b81aa61a1eb3f39812f`. [Provenance](game/quake/monsters/README.md) · [License](game/quake/monsters/COPYING) · [Credits](game/quake/monsters/CREDITS) |
| Wicked Engine and its dependencies | Wicked Engine v0.72.156 uses the MIT license. Its distribution includes notices for Jolt, the DirectX Shader Compiler and other components. [Wicked Engine license](https://github.com/turanszkij/WickedEngine/blob/accaa68f838f95ec4b381f877cc86fcee9f4b60b/LICENSE.txt) · [Third-party notices](https://github.com/turanszkij/WickedEngine/blob/accaa68f838f95ec4b381f877cc86fcee9f4b60b/third_party_software.txt) |
| Microsoft Visual C++ runtime DLLs | The Windows ZIP includes unmodified x64 runtime libraries from the Microsoft Visual Studio 2022 redistributable, under Microsoft's distribution terms. [Redistributable components](https://learn.microsoft.com/en-us/visualstudio/releases/2022/redistribution) |

Each Windows ZIP includes notices for its components in `licenses/`. In the LibreQuake demo, skeletal-model notices are also in `content/visual/monsters/`, and the input file hashes are in `content/visual/sources.json`.
