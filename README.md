# LTech27

**English** · [Русский](README.ru.md)

![The LTech27 mascot at a drafting table with a scale model of a game level](docs/media/ltech27-banner.jpg)

LTech27 is a C++17 and daScript game engine for Windows x64, inspired by the architecture of LithTech. Gameplay classes define how items, weapons, and enemies behave. The server simulates the world, while the client handles input, renders the scene through Wicked Engine, and plays audio. Single-player and multiplayer use the same gameplay host.

## Engine architecture

| Subsystem | Responsibility |
| --- | --- |
| Gameplay framework | Maps place objects by class name. daScript modules define pickups, ammunition, damage, and enemy behavior. A class can be reused across maps. [Class registry](game/gameplay/common/catalog.das) · [daScript world](game/gameplay/world.das) |
| Server and physics | The dedicated server runs headless without a GPU. In the test room it steps Jolt physics at 60 Hz, validates player actions, and sends world snapshots over UDP at 20 Hz. [Gameplay host](engine/room_host.cpp) · [Physics](engine/room_physics.cpp) · [Network server](engine/lan_server.cpp) |
| Client | The client turns input into commands and updates objects and the HUD from server state. In the LibreQuake demo, client-side scripts also control the HUD and first-person weapon presentation. [Room client](engine/client.cpp) · [Demo scripting](engine/README.md#правка-демо-librequake-на-dascript) |
| World streaming | A map manifest references submaps by persistent GUID. When a daScript trigger requests a submap, the server reads it asynchronously, adds its collision geometry, and tells clients which revision to display. [BrushRoom manifest](engine/editor/examples/BrushRoom.ltmap) · [Streaming implementation](engine/submap_stream.cpp) |

In the gameplay test room, two players can press **E** on the same shotgun. The server awards it once. When its owner shoots the ogre, both clients see the result. A separate room demonstrates hot reload and saved state. You can change a moving door’s speed in daScript, or load a save and restore its position, collision, and the player’s inventory together. [Shotgun scenario](engine/README.md#тестовая-комната-игрового-фреймворка) · [Pickup and door scripts](game/room/objects.das)

## Games and samples

- **LibreQuake** is a playable demo of *Baseless Base Banter* for single-player and co-op. Extract the archive and run `quake_client.exe`. [Windows x64 download](https://github.com/hutler/LTech27/releases/download/v0.1.0/LTech27-LibreQuake-Windows-x64.zip) · [Controls and server setup](engine/README.md#демо-librequake)
- **Foundry Arena** is a co-op map with enemy waves and four weapons. Run `ltech_client.exe --arena` from an engine build. [Game rules and LAN setup](engine/README.md#foundry-arena)
- **BrushRoom** demonstrates world streaming. Entering a trigger loads the West submap. Both clients see the new ledge, and the server gives it collision. [Two-client walkthrough](engine/README.md#brushroom-в-игровом-рантайме)

## World editor

The XnWidgets editor works with the same map files as the runtime. Its Brush Tool is a C++ plugin. Drag on the floor to create a box on the grid, then drag a face to resize it. The Inspector shows its dimensions. In the Hierarchy, you can move several objects between submaps and undo the whole move with **Ctrl+Z**. [Plugin interface](engine/editor/tool_api.h) · [Editor guide](engine/README.md#редактор-мира-на-xnwidgets)

**[Download the Windows x64 editor with BrushRoom](https://github.com/hutler/LTech27/releases/download/v0.3.0/LTech27-Editor-BrushRoom-Windows-x64.zip)**. Extract the entire ZIP into a writable folder and run `ltech_xn_editor.exe`. BrushRoom opens automatically. The editor requires Windows 10 or 11 and a DirectX 12 GPU. [Release notes and checksum](https://github.com/hutler/LTech27/releases/tag/v0.3.0)

## Build from source

Install Visual Studio 2022 with the x64 C++ tools, the Windows SDK, and CMake 3.26 or later. The clone command fetches Wicked Engine as a submodule. CMake downloads daScript and XnWidgets on first configuration.

```powershell
git clone --recurse-submodules https://github.com/hutler/LTech27.git
cd LTech27
cmake -S engine -B build/win64 -G "Visual Studio 17 2022" -A x64 -DLTECH_XN_EDITOR=ON
cmake --build build/win64 --config Release --target ltech_client ltech_server ltech_xn_editor
.\build\win64\bin\Release\ltech_client.exe --gameplay-room
```

The detailed walkthroughs are in Russian. [Build, controls, and tests](engine/README.md) · [Dedicated server and LAN](engine/README.md#выделенный-сервер-и-lan) · [Asset converters](tools/quake_assets/README.md)

## License

LTech27 code and original test assets use the MIT license. Wicked Engine, XnWidgets, daScript, and LibreQuake assets retain their respective licenses and credits. [LTech27 license](LICENSE) · [Third-party notices](THIRD-PARTY-NOTICES.md)
