#include "../plugin.h"
#include "../layout.h"
#include "../toolbar_icons.h"
#include "scene_import.h"
#include "content_browser.h"
using namespace studio;
using namespace xn;

extern "C" __declspec(dllexport) bool ltechToolbarIcon(const char* id,ui::Icon& out) {
    return stockCommandIcon(id,out,{{"map.new",Glyph::newMap},{"map.open",Glyph::openMap},
                                    {"map.save",Glyph::save},{"content.refresh",Glyph::refresh},{"content.import",Glyph::importScene}});
}

extern "C" __declspec(dllexport) CommandMenu ltechCommandMenu(const char* id) {
    const std::string_view command=id;
    return command=="map.new" || command=="map.open" || command=="map.save" || command=="content.import" || command=="content.import.file"
        ?CommandMenu::file:CommandMenu::none;
}

extern "C" __declspec(dllexport) bool ltechRegisterPlugin(std::uint32_t version,EditorHost& host,Plugin& p) {
    if (version!=pluginApiVersion) return false;
    auto browser=std::make_shared<content::Browser>(host);
    auto* interaction=dynamic_cast<EditorInteraction*>(&host);
    auto hasProject=[&]{ return !host.projectFile().empty(); };
    p.id="studio.content";
    p.resolveAsset=[browser](const std::string& id){return browser->resolvePrefab(id);};
    p.modes={{"content.browse",L"Content",20}};
    p.commands={
        {"map.new",L"New Map",30,[&]{host.chooseMap(true);},hasProject,{L'N'}},
        {"map.open",L"Open Map",40,[&,browser]{
            const auto file=browser->selected();
            if (_wcsicmp(file.extension().c_str(),L".ltmap")==0 && fs::is_regular_file(file)) host.openMapFile(file);
            else host.chooseMap(false);
        },hasProject,{L'O'}},
        {"map.save",L"Save Map",50,[&]{host.document()->save();host.changed(Change::properties);},
            [&]{return host.document() && host.document()->dirty();},{L'S'}},
        {"content.import",L"Import Wicked Scene…",90,[&,browser,interaction]{
            const auto file=interaction->chooseAssetFile(L"Import Wicked Scene",L"wiscene");
            if (!file.empty()) {
                browser->refresh(importWickedScene(host.projectFile(),file,browser->currentFolder()));
                interaction->showPanel(contentPanel);
            }
        },[hasProject,interaction]{return interaction && hasProject();},{L'I'},"content.browse"},
        {"content.openSelection",L"Open Selected Asset",0,[browser]{browser->activate();},hasProject,{},{},false},
        {"content.newFolder",L"New Folder",0,[&host]{host.execute("content.create.folder");},hasProject,{},{},false},
        {"content.refresh",L"Refresh Content",100,[browser]{browser->refresh();},hasProject,{},"content.browse"}
    };
    browser->addCommands(p);
    p.panels.push_back({contentPanel,L"Content Browser",browser->form()});
    p.refresh=[&,browser,interaction](Change change){
        if (change==Change::document) browser->refresh();
        if (change==Change::mode && host.activeMode()=="content.browse") {
            browser->refresh();
            if (interaction) interaction->showPanel(contentPanel);
        }
    };
    return true;
}
