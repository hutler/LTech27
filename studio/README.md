# LTech27 Studio

## Build and run

From the repository root on Windows x64, with Visual Studio 2022 and CMake 3.26 or later, run

```powershell
cmake -S studio -B build/studio -G "Visual Studio 17 2022" -A x64
cmake --build build/studio --config Release
ctest --test-dir build/studio -C Release -L headless --output-on-failure
.\build\studio\Release\ltech_studio.exe
```

Initialize the Wicked Engine submodule for the viewport renderer, native importers, resource codecs and test assets. CMake builds the conversion worker in `tools/` beside Studio and fetches XnWidgets v0.31.0 and Daslang 0.6.5. To use a local checkout of the pinned XnWidgets revision, set `-DFETCHCONTENT_SOURCE_DIR_XNWIDGETS=<path>`.

Studio and its plugins use XnWidgets for editor controls and share the workspace theme. Each viewport mounts its render-mode selector in an XnWidgets form above the Wicked swap chain. File pickers and system message dialogs use the OS. File/Edit and the Content Browser and compact toolbar popups currently use the Windows menu adapter pending the corresponding XnWidgets API.

## Create a project and map

A Studio map (`.ltmap`) names its sublevels and startup sublevel, and can refer to a Wicked scene through `baseScene`. A sublevel (`.ltsegment`) owns its placed instances. A model imported as `.prefab.wiscene` is a reusable Wicked scene archive. Its asset ID can appear in many instances, each with its own GUID and position.

1. Choose **File → New Project** and save a named `.ltproject` in its own folder. Studio creates `Content/Maps` beside it. **File → Open Project** accepts an existing project. The **Project** panel lists recent projects.
2. Choose **File → New Map**. Studio writes a `.ltmap` and a separate `.ltsegment` for the **Main** startup sublevel. **Open Map** opens a map selected in the Content Browser or prompts for a file.
3. **Scene Outliner** groups objects by sublevel. In **Sublevels**, click a row to set the placement destination. Opening a map activates its startup sublevel.
4. Drag a prefab tile into **Perspective** to place its pivot on the ground grid, or into an orthographic view to place it on that view's grid plane. **Scene Outliner** selects the new instance. **Details** shows its position, GUID and prefab link.
5. Save with **Ctrl+S** and reopen the map. Each instance lives in its sublevel's `.ltsegment` and resolves its prefab by Asset ID. Moving or renaming the source inside Studio preserves the link. A missing source keeps its instance and position visible. Studio checks edited sublevels and the manifest for conflicting disk changes before saving.

**Ctrl+Shift+N** and **Ctrl+Shift+O** create and open projects. **Ctrl+N** and **Ctrl+O** create and open maps. To launch directly into a map, pass the project file followed by the map file.

## Edit in multiple viewports

The **Perspective**, **Top**, **Bottom**, **Left** and **Right** tabs share the open map and selection. Drag a tab out of the main window to float it, or onto a docking target to keep two views side by side. Reopen a closed tab from **View**. Each camera keeps its own pan and zoom while the document is open.

| Action | Perspective | Orthographic |
| --- | --- | --- |
| Select and move | Left-drag the mesh across the horizontal plane at its current height | Left-drag its marked pivot in the view plane |
| Navigate | Right-drag to orbit, middle-drag to pan, scroll to zoom, **F** to center on the selection | Middle-drag to pan, scroll to zoom around the pointer |
| Place | Drop a prefab onto the ground plane | Drop at the cursor with the perpendicular coordinate set to zero |

Dragging snaps to a one-metre grid. Hold **Ctrl** for free movement or press **Esc** to discard the preview. Releasing the mouse commits one document edit. **Ctrl+Z** and **Ctrl+Y** undo and redo across views. Top and Bottom show X/Z. Left and Right show Z/Y.

Select a prefab and focus a viewport. **W** moves along world axes in one-metre steps, **E** rotates about a world axis in 15° steps, and **R** scales along a local axis in steps of 10% of its starting scale. The Level toolbar also selects these tools. Drag a colored arrow, ring or scale handle. Hold **Ctrl** at mouse-down for a continuous gesture. Each drag previews across views and commits on release. The sublevel stores the instance rotation as an XYZW quaternion and its scale as XYZ factors. Older position-only instances open with identity rotation and unit scale.

### Viewport shading

Each viewport has a render mode selector above its image. Perspective opens in **Lit** and the orthographic views open in **Wireframe**. All five views use the same Wicked scene and graphics device. Each window owns its camera, render targets and mode. Orthographic windows reuse their last frame until the scene, selection, camera, size or display settings change.

| Mode | Image |
| --- | --- |
| Wireframe | Triangle edges of the actual mesh |
| Lit | Original materials under scene lighting. A scene without lights receives a Studio key and fill light for preview. |
| Unlit | Textured base color, independent of scene lights |
| Detail Lighting | Neutral gray surface under scene lighting, with normal-map detail |
| Shaded Unlit | Textured base color with brighter grazing angles and darker material occlusion. Normal maps shape the effect as the camera moves. |

Shaded Unlit follows Joe Wintergreen's Hammer-style preview. It uses the world-space surface normal, the direction to the viewer and squared material AO. A black preview pixel retains its ordinary surface shading, which preserves effects such as emission on a black base. [Reference material graph](https://pastebin.com/PS3RtE6M)

These are inspection settings. They never enter a map save or a source asset. The mode list for the native selector is in [render_modes.h](plugins/render_modes.h). Studio stages its shader overrides in its own build output.

## Import a Wicked Engine scene

Open a project, choose **Content** in the toolbar mode selector and click the **Import Wicked Scene…** icon (an arrow entering a tray). Select a `.wiscene` file. **File → Import Wicked Scene…** and **Ctrl+I** invoke the same command from either editor mode.

The Content plugin checks the Wicked archive header and copies the original bytes into the selected folder. Importing at the Content root defaults to `Content/Scenes`. The Content Browser opens and selects the imported file. Reopening the project reads the assets from disk. Selecting the project copy again reveals that asset. Importing another source with the same filename reports a conflict and preserves the existing copy.

The import adds the scene to the project's assets. For a self-contained scene, embed resources when saving it in Wicked. For a scene that references external textures, audio or other files, copy those dependencies alongside the imported archive using the relative paths the scene expects.

The headless import test uses Wicked Engine's `cube.wiscene`. It imports via the Content toolbar, removes the external source and opens the project with fresh plugin instances. It checks the asset's tree location and bytes, and exercises cancellation, filename conflicts and invalid input.

## Browse project assets

The folder tree on the left sets the scope of the asset view. The **Tiles** tab uses the XnWidgets tile grid to show each asset's name and type. Visible Wicked scenes request their embedded JPEG thumbnails from a background worker. Type icons appear immediately. **Details** shows filenames, types and project paths. Switching tabs, resizing the browser or refreshing its contents preserves the selected asset while it remains in the results.

Double-click a folder or press **Enter** to enter it. Activate a map the same way to open it. Use **Back**, **Forward** or **Parent Folder** to navigate. Search and type filters include matching assets in subfolders.

### Create

Right-click a folder or empty space in the Content Browser. Choose **New Asset** and the asset type, then type the name under its icon. **New Folder…** works the same way. **Enter** creates the file or folder in the destination and selects it. **Esc** discards the temporary tile. A conflicting name stays editable.

| Item | Result in the current folder |
| --- | --- |
| Folder | Studio selects the new folder in its parent. |
| Wicked Scene | An empty native `.wiscene` archive. |
| Prefab | A `.prefab.wiscene` archive with a single transform named **Prefab Root**. Wicked can instantiate the scene multiple times. |
| daScript / Lua Script | A UTF-8 `.das` or `.lua` file. Double-click to edit and save its source in Studio. |
| Map | A `.ltmap` document and its **Main** sublevel. |

Scene and prefab templates are generated with the pinned Wicked serializer and embedded in the Content plugin. The optional [template tool](tools/wicked_templates.cpp) reads the archives back and verifies that two prefab instances get independent roots. It can be built separately with `cmake -S studio/tools -B build/template-tools`.

### Organize assets

Right-click an asset or folder to open its actions. **F2** edits the name below the icon and preserves the file extension. **Enter** accepts the name and **Esc** cancels. **Ctrl+D** duplicates, **Ctrl+C/X/V** copy, cut and paste within the project, and **Delete** offers to move the item to the project trash. **Move To…** and **Copy To…** let you choose a destination folder directly. Drag an item onto a folder in either pane to move it, hold **Ctrl** to copy, or press **Esc** to cancel. **Ctrl-click** toggles individual assets and **Shift-click** selects a range. Drag any selected member onto a folder tile or a folder in the tree to move the group. **F2** on a group takes a base name and numbers the items in display order, such as `Supply_01.prefab.wiscene` and `Supply_02.prefab.wiscene`. A conflicting destination stops the entire move or rename. Prefab instances keep their asset IDs. The trash confirmation lists referenced prefab instances by map and sublevel, including unsaved edits in the open map. **Delete** moves the selection to project trash in one operation. **Restore Last Deleted** restores the whole group, including after reopening the project. The project keeps its trash under `.ltech-studio/Trash`, outside the content tree.

### Import files into the current folder

Right-click a folder in the tree or the tile grid and choose **New Folder…** or **Import Assets…**. A right-click on empty grid space uses the open folder. On an asset, the destination is its containing folder. **File → Import Assets…** uses the open folder. The picker accepts multiple source files and runs the registered importer for each.

| Source | Result |
| --- | --- |
| OBJ, FBX, glTF, GLB, VRM, VRMA, PLY | A placeable `.prefab.wiscene` written by the pinned Wicked importer and scene serializer. Keep source dependencies accessible during conversion. |
| PNG, JPEG, BMP, TGA, HDR | DDS with one mip level. The converter preserves 16-bit and floating-point inputs and expands grayscale and alpha into RGBA. |
| HEIC, HEIF | RGBA8 DDS using the installed Windows HEIF decoder. |
| DDS, WAV, OGG | Original bytes. Wicked reads these formats directly. |
| Other file types | A copy in the chosen folder. Existing Studio maps retain their map-aware import behavior. |

Model conversion and wireframe extraction use a windowless Wicked D3D12 device. Image conversion and file copies run on the CPU. The model worker reads its output back with Wicked before publication. An existing output name or failed conversion leaves existing project files intact.

Double-click a scene or prefab to see its **Asset Details** and use **Reimport From…** to replace its Wicked archive while preserving its name and Asset ID.

Studio writes versionable `.ltasset` files beside managed scenes, prefabs, scripts, DDS textures and native sounds. Move or rename the asset in Studio to carry its metadata along. Duplicates receive new IDs. For older project files use **Asset Details → Register Asset**. Commit the asset and its metadata together. Keep external files referenced by Wicked archives and scripts at the relative paths those assets expect.

Duplicating a map also creates independent sublevels. Studio checks the map's segment paths before moving or deleting files. To move a map with its existing segments into a different directory, move their enclosing folder together. The **Show in Explorer** command reveals the selected item on disk.

## Editor automation

The Content Browser, the daScript module `ltech_studio`, and the local MCP server share the prefab reference query. The UI includes pending changes in the open map. The two headless adapters read saved project documents and report map paths, sublevels, instance GUIDs and asset IDs. Check `unreadableMaps` before treating an empty result as complete.

The Release build includes `tools/ltech_studio_tools.exe` and an example script. From the Release directory, pass the GUID shown in the prefab's **Asset Details**.

```powershell
.\tools\ltech_studio_tools.exe --script C:\Projects\Game\Game.ltproject .\tools\prefab_references.das '11111111-2222-4333-8444-555555555555'
```

Scripts export `run(argument : string) : string`. The example calls `prefab_references(argument)` and returns the JSON report.

For an MCP client, register `ltech_studio_tools.exe` as a stdio server with the arguments `--mcp` and the absolute path to the project's `.ltproject` file. After initialization, `tools/list` advertises the read-only tool `prefab_references`. Call it with `{"assetId":"<asset-guid>"}`. The server returns the report in `structuredContent` and a JSON text item. This first adapter runs independently of the editor window.

## Menus, toolbar and panels

**File** contains project, map and import commands. **Edit** provides document Undo and Redo, along with editing commands for the focused text field. **View** controls panel visibility and resets the layout. Close the **Project** tab with **×** and use **View → Project** to restore it to its original group and position. Studio remembers hidden tabs across restarts. Layout and recent projects are stored under `%LOCALAPPDATA%/LTech27/Studio`.

The toolbar stays above the docked panels. Hover over an icon to see its command and shortcut. The highlighted **Grid** button indicates that the viewport grid and axes are visible. In a narrow window, **⋯** opens the command list.

| Mode | Tools |
| --- | --- |
| Level (initial mode) | **Grid** toggles the viewport grid and axes. |
| Content | **Import Wicked Scene…** imports a scene. **Refresh Content** rereads the project files. Entering the mode also reveals and refreshes the Content Browser. |

Switching modes keeps the open document and any unsaved changes. Panels can be detached or grouped as tabs.

## Extend Studio

The host owns the document, windows, docking, toolbar and command dispatch. It discovers DLLs in `plugins/` beside the executable. The bundled **Project**, **Content** and **Level** plugins use the same API as extensions.

1. Build a C++17 DLL against `studio_plugin_sdk`, using the host's MSVC version, configuration, shared CRT and pinned XnWidgets headers. Studio Plugin API v8 shares full instance transforms between the Level plugin and its Wicked renderer through the host's `ViewportProvider` service. Rebuild plugins compiled against an earlier SDK.
2. Export `extern "C" __declspec(dllexport) bool ltechRegisterPlugin(std::uint32_t version, studio::EditorHost& host, studio::Plugin& plugin)`. Check `version` against `studio::pluginApiVersion` before using the arguments. Register descriptors and callbacks here. Access the active document and mounted views inside callbacks.
3. Give plugins, modes and commands unique string IDs. Give panels stable positive numeric IDs so saved layouts can locate them. A command has a label and an action. Its optional `mode` scopes the toolbar button, `order` sorts it, `enabled` controls invocation and `checked` supplies toggle state. The lowest-order mode opens first. Studio checks for duplicate IDs, shortcut conflicts and unknown modes before creating the window.
4. Copy the DLL into `plugins/` and restart Studio. Run `ltech_studio.exe --check-shell` to validate registration headlessly and inspect its exit code. Distribute the executable with `plugins/`, `tools/`, `shaders/`, `dxcompiler.dll` and the bundled licenses.

Through `EditorHost`, plugins can read the active document and mode, dispatch a command by ID and signal changes to documents, objects, assets, properties and mode on the UI thread. Importer plugins register lowercase source extensions and an output suffix with a conversion callback. Studio supplies a private staging path and publishes a successful result in the current folder. A native-format registration can instead declare a browser type and use the byte-preserving copy operation. Hosts that implement `EditorInteraction` also provide a file picker and panel reveal.

Plugins can export `ltechToolbarIcon(const char* commandId, xn::ui::Icon& out)` to provide icon artwork and DPI variants in `0xAARRGGBB` format. Return `true` for supported commands. Studio uses a generic icon for other toolbar commands. To place a command in the native menu, export `studio::CommandMenu ltechCommandMenu(const char* commandId)` and return `file`, `edit` or `none`. Use C linkage and `__declspec(dllexport)` for both exports. See the [API](plugin.h), [Content plugin](plugins/content.cpp), [Project plugin](plugins/project.cpp) and [Level plugin](plugins/level.cpp).

## Runtime compatibility

New maps use the `ltech.world` v1 manifest and the `test-room.wiscene` base scene. To validate a map with the dedicated server, run it from the project directory with a relative manifest path. This also supports project directories containing Cyrillic characters on Windows systems with a non-UTF-8 system code page.

```powershell
& 'C:/LTech27/runtime/ltech_server.exe' --world Content/Maps/Test.ltmap --check-headless
```
