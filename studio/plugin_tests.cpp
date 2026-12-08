#include "modules.h"
#include "toolbar.h"
#include "layout.h"
#include "editor_menus.h"
#include "plugins/content_browser.h"
#include "native_control.h"
#include "studio_theme.h"
#include "test_desktop.h"
#include "plugins/level_views.h"
#include "importers/run_worker.h"
#include <algorithm>
#include <iostream>

namespace studio { void testProjectTab(const Registry&); }

namespace {
using namespace studio;
using namespace xn;
void require(bool ok,const char* message) { if (!ok) throw std::runtime_error(message); }

struct TestView : ui::FormView {
    std::map<int,std::wstring> values;
    std::map<int,bool> enabled;
    std::vector<ui::TreeNode> rows;
    ui::TableRows assetRows;
    std::wstring folderName;
    std::function<int(ui::Form&,TestView&)> dialogAction;
    int tableSelection=0;
    std::map<int,int> choices;
    int combo=0,tree=0;
    std::wstring text(int id) const override { return values.at(id); }
    bool checked(int) const override { return false; }
    void setText(int id,const std::wstring& value) override { values[id]=value; }
    bool setTextSilently(int id,const std::wstring& value) override { setText(id,value);return true; }
    void setEnabled(int id,bool value) override { enabled[id]=value; }
    int selectedIndex(int id) const override { return choices.count(id)?choices.at(id):combo; }
    void setSelectedIndex(int id,int value) override { choices[id]=value; }
    bool setTableRows(int,ui::TableRows snapshot) override {assetRows=std::move(snapshot);return true;}
    int selectedTableRowId(int) const override {return tableSelection;}
    bool setSelectedTableRowId(int,int id) override {tableSelection=id;return true;}
    int showDialog(ui::Form dialog) override {
        TestView fields;
        fields.values[1]=folderName;
        const int action=dialogAction?dialogAction(dialog,fields):(folderName.empty()?2:3);
        dialog.onAction(fields,action);
        return 0;
    }
    bool setTreeNodes(int,std::vector<ui::TreeNode> nodes) override { rows=std::move(nodes);return true; }
    int selectedTreeId(int) const override { return tree; }
    bool setSelectedTreeId(int,int id) override { tree=id;return true; }
    void focus(int) override {}
    void setTitle(const std::wstring&) override {}
    void setScale(double) override {}
    void setTopmost(bool) override {}
    void setTheme(const ui::Theme&) override {}
    void setStyle(int,std::shared_ptr<const ui::ControlStyle>) override {}
    std::optional<ui::Color> chooseColor(ui::Color) override { return {}; }
    void close() override {}
};

struct TestHost : EditorHost,EditorInteraction,ViewportProvider {
    Modules modules;
    std::unique_ptr<Registry> registry;
    fs::path file;
    std::optional<Map> map;
    std::vector<fs::path> recent;
    std::map<int,TestView> panels;
    int mapRequests=0, repaints=0, assetRequests=0, shownPanel=0;
    fs::path assetSource;
    fs::path openedMap;
    ui::FormView* mountedContent=nullptr;
    const fs::path& projectFile() const override { return file; }
    const std::vector<fs::path>& recentProjects() const override { return recent; }
    Map* document() override { return map?&*map:nullptr; }
    const std::string& activeMode() const override { return registry->mode(); }
    void selectMode(const std::string& id) override { if (registry->select(id)) changed(Change::mode); }
    ui::FormView* form(int id) override { return id==contentPanel && mountedContent?mountedContent:&panels[id]; }
    ViewportRenderer* viewportBackend=nullptr;
    LevelViews* levelViews=nullptr;
    std::unique_ptr<ViewportRenderer> createViewports(LevelViews& views) override {
        levelViews=&views;
        auto backend=makeWickedViewports(views);
        viewportBackend=backend.get();
        return backend;
    }
    void chooseProject(bool) override {}
    void chooseMap(bool) override { ++mapRequests; }
    void openProjectFile(const fs::path& path) override {
        file=studio::openProject(path);
        map.reset();
        changed(Change::document);
    }
    fs::path chooseAssetFile(const std::wstring& title,const std::wstring& extension) override {
        require(((title==L"Import Wicked Scene" || title==L"Reimport Wicked Scene") && extension==L"wiscene") ||
                (title==L"Import Assets" && extension==L"*"),"Asset file picker");
        ++assetRequests;
        return assetSource;
    }
    void showPanel(int panel) override { shownPanel=panel; }
    void openMapFile(const fs::path& path) override { openedMap=path; map=openMap(file,path);changed(Change::document); }
    RECT dropArea{};
    const AssetImporter* importerFor(const fs::path& f) const override {return registry?registry->importerFor(f):nullptr;}
    fs::path resolveAsset(const std::string& id) const override {return registry->resolveAsset(id);}
    bool dropAsset(int x,int y,const DragAsset& asset,bool commit) override {
        if (!PtInRect(&dropArea,{x,y})) return false;
        return registry->drop({topView,x-dropArea.left,y-dropArea.top,dropArea.right-dropArea.left,dropArea.bottom-dropArea.top},asset,commit);
    }
    void changed(Change change) override {
        for (const auto& p:registry->plugins()) if (p.refresh) p.refresh(change);
    }
    void execute(const std::string& id) override { registry->execute(id); }
    void repaint() override { ++repaints; }
};

const ui::Widget& widget(const ui::Form& form,const std::wstring& label) {
    const auto& strip=form.content.children.back();
    require(strip.type==ui::Type::toolbar,"XnWidgets toolbar");
    for (const auto& child:strip.children) if (child.text==label) return child;
    throw std::runtime_error("Missing toolbar widget");
}

void testToolbar(const fs::path& directory,const fs::path& scratch) {
    TestHost host;
    host.registry=std::make_unique<Registry>(host.modules.load(directory,host));
    auto& r=*host.registry;
    require(r.plugins().size()==6 && r.modes().size()==2 && r.mode()=="level.edit","Stock DLL discovery and default mode");
    const auto& icons=host.modules.commandIcons();
    for (const auto* command:r.commands()) if (command->toolbar)
        require(icons.count(command->id)!=0,"Every stock toolbar command supplies artwork");
    Toolbar bar(r,host,icons);
    auto level=bar.makeForm(r.mode(),false);
    TestView input;
    const auto& selector=level.content.children.at(1);
    require(selector.type==ui::Type::comboBox && selector.options==std::vector<std::wstring>{L"Level",L"Content"},"Mode selector");
    for (const auto* mode:r.modes()) {
        const auto form=bar.makeForm(mode->id,false);
        for (const auto* command:r.toolbar(mode->id)) {
            const auto& button=widget(form,command->label);
            require(button.showsIconOnly() && button.icon==icons.at(command->id) && !button.tooltip.empty(),"Caption, tooltip and plugin icon");
            for (int size:{18,23,27,36,54}) {
                const auto* raster=button.icon->rasterFor(size);
                require(raster && raster->width==size && raster->height==size,"DPI icon variant");
                require(raster->pixels.front()==0 && std::any_of(raster->pixels.begin(),raster->pixels.end(),
                    [](auto p){return (p>>24)>200;}),"Visible ink on transparent canvas");
            }
        }
    }
    require(widget(level,L"New Project").tooltip.find(L"Ctrl+Shift+N")!=std::wstring::npos,"Shortcut tooltip");
    require(widget(level,L"Grid").checked && widget(level,L"Grid").type==ui::Type::toggleButton,"Checked grid icon");
    level.onAction(input,widget(level,L"New Map").id);
    require(host.mapRequests==0 && !r.execute("map.save"),"File commands unavailable before opening project");
    level.onChange(input,widget(level,L"Grid").id);
    require(host.repaints==1,"Toolbar toggle callback");
    host.file=createProject(scratch/L"Coop.ltproject");
    level.onAction(input,widget(level,L"New Map").id);
    require(host.mapRequests==1,"Same button after opening project");
    host.map=createMap(host.file,scratch/L"Content/Maps/Main.ltmap");
    host.changed(Change::document);
    require(host.panels[levelsPanel].rows.size()==1,"Plugin sublevel outliner read the live document");
    host.map->setName("Unsaved");
    const auto path=host.map->file;
    const auto guid=host.map->levels.front().id;
    input.combo=1;
    level.onChange(input,selector.id);
    require(r.mode()=="content.browse" && host.map->dirty() && host.map->levels.front().id==guid,"Changing mode keeps dirty map");
    require(!r.execute("level.grid") && host.repaints==1 && r.execute("content.refresh"),"Mode command routing");
    auto content=bar.makeForm(r.mode(),false);
    widget(content,L"Refresh Content");
    content.onAction(input,widget(content,L"Save Map").id);
    require(!r.execute("map.save") && openMap(host.file,path).name()=="Unsaved","Save button writes and disables");
    require(!r.select("missing") && r.mode()=="content.browse","Unknown mode preserves active mode");
    host.selectMode("level.edit");
    const auto tools=r.toolbar(r.mode());
    require(!tools.back()->checked() && !r.execute("content.refresh"),"Mode tool state persists");
    require(!widget(bar.makeForm(r.mode(),false),L"Grid").checked,"Unchecked grid icon");
    require(widget(bar.makeForm(r.mode(),true),L"Tools…").showsIconOnly(),"Compact overflow icon");
    const CommandIcons noIcons;
    Toolbar legacy(r,host,noIcons);
    require(widget(legacy.makeForm(r.mode(),false),L"Save Map").showsIconOnly(),"Fallback for plugins without artwork");
}

const ui::Form& browserForm(const TestHost& host) {
    for (const auto& p:host.registry->plugins()) for (const auto& panel:p.panels)
        if (panel.id==contentPanel) return std::get<ui::Form>(panel.content);
    throw std::runtime_error("Missing content panel");
}
void checkBrowserScene(TestHost& host,const fs::path& name,bool selected) {
    auto& view=host.panels.at(contentPanel);
    const auto dir=std::find_if(view.rows.begin(),view.rows.end(),[](const auto& row){return row.text==L"Scenes";});
    require(dir!=view.rows.end(),"Scenes folder in Sources");
    if (!selected) {
        view.tree=dir->id;
        browserForm(host).onChange(view,content::folders);
    }
    require(view.tree==dir->id && view.assetRows.ids.size()==1,"Exactly one asset under Scenes");
    const auto id=view.assetRows.ids.front();
    require(view.assetRows.cell(id,0)==name.stem() && view.assetRows.cell(id,1)==L"Wicked Scene","Imported asset name and type");
    if (selected) require(view.tableSelection==id,"Imported asset selected");
}

void testImport(const fs::path& directory,const fs::path& scratch,const fs::path& fixture) {
    const auto project=createProject(scratch/L"Project/Coop.ltproject");
    const auto source=scratch/L"Двор.wiscene";
    fs::copy_file(fixture,source);
    const auto dest=project.parent_path()/L"Content/Scenes"/source.filename();
    {
        TestHost host;
        host.registry=std::make_unique<Registry>(host.modules.load(directory,host));
        Toolbar bar(*host.registry,host,host.modules.commandIcons());
        const auto level=bar.makeForm(host.activeMode(),false);
        for (const auto& item:level.content.children.back().children)
            require(item.text!=L"Import Wicked Scene…","Import belongs to Content toolbar");
        host.selectMode("content.browse");
        auto content=bar.makeForm(host.activeMode(),false);
        const auto& button=widget(content,L"Import Wicked Scene…");
        require(button.showsIconOnly() && button.icon==host.modules.commandIcons().at("content.import"),"Import artwork from DLL");
        TestView input;
        content.onAction(input,button.id);
        require(host.assetRequests==0,"Disabled import before project opens");
        host.openProjectFile(project);
        content.onAction(input,button.id);
        require(host.assetRequests==1 && !fs::exists(dest),"Cancel leaves project untouched");
        host.assetSource=source;
        content.onAction(input,button.id);
        checkBrowserScene(host,source.filename(),true);
        require(host.shownPanel==contentPanel && readFile(dest)==readFile(fixture),"Imported scene is byte-identical");
        host.assetSource=dest;
        content.onAction(input,button.id);
        checkBrowserScene(host,source.filename(),true);
        auto rejects=[&](const fs::path& path){
            host.assetSource=path;
            try { content.onAction(input,button.id); } catch (const std::exception&) { return true; }
            return false;
        };
        writeFile(source,"different source",true);
        require(rejects(source) && readFile(dest)==readFile(fixture),"Same-name import keeps original asset");
        const auto bad=scratch/L"Broken.wiscene";
        writeFile(bad,"bad",false);
        require(rejects(bad) && !fs::exists(dest.parent_path()/bad.filename()),"Truncated archive rejected");
        require(rejects(project),"Unexpected extension rejected");
        require(std::distance(fs::directory_iterator(dest.parent_path()),fs::directory_iterator{})==2 &&
                fs::exists(fs::path(dest).concat(L".ltasset")),"Only archive and stable metadata are published");
    }
    fs::remove(source);
    TestHost reopened;
    reopened.registry=std::make_unique<Registry>(reopened.modules.load(directory,reopened));
    reopened.openProjectFile(project);
    checkBrowserScene(reopened,dest.filename(),false);
    require(readFile(dest)==readFile(fixture),"Reopened project is independent of the source");
    std::cout<<"Wicked cube imported through toolbar and found after a fresh project open\n";
}

POINT tilePoint(ui::win32::EmbeddedForm& view,const std::wstring& label,bool select=true) {
    auto& native=dynamic_cast<NativeControl&>(view);
    HWND details=native.widgetWindow(content::assets),grid=native.widgetWindow(content::assetGrid);
    int id=0;
    std::wstring names;
    for (int i=0;i<ListView_GetItemCount(details);++i) {
        wchar_t name[200]{};
        ListView_GetItemText(details,i,0,name,200);
        names+=std::wstring(name)+L" ";
        if (label==name) {
            view.setSelectedIndex(content::assets,i);
            id=view.selectedTableRowId(content::assets);
            break;
        }
    }
    auto* controller=view.tiles(content::assetGrid);
    if (!id || !controller || (select && !controller->select(id)))
        throw std::runtime_error("Tile missing: "+fs::path(label).u8string()+" in "+fs::path(view.text(content::location)).u8string()+", items: "+fs::path(names).u8string());
    RECT rect{};GetClientRect(grid,&rect);
    for (int y=8;y<rect.bottom;y+=8) for (int x=8;x<rect.right;x+=8)
        if (native.tileAt(content::assetGrid,x,y)==id) return {x,y};
    throw std::runtime_error("Tile has no visible hit target");
}
void beginTileDrag(ui::win32::EmbeddedForm& view,const std::wstring& label,bool select=true) {
    auto point=tilePoint(view,label,select);
    HWND grid=dynamic_cast<NativeControl&>(view).widgetWindow(content::assetGrid);
    SendMessageW(grid,WM_LBUTTONDOWN,MK_LBUTTON,MAKELPARAM(point.x,point.y));
    auto dx=MulDiv(10,GetDpiForWindow(grid),96);
    SendMessageW(grid,WM_MOUSEMOVE,MK_LBUTTON,MAKELPARAM(point.x+dx,point.y));
    require(GetCapture()==grid,"Native tile gesture captures the pointer");
}
std::vector<uint32_t> paintGrid(HWND grid) {
    RECT rect{};GetClientRect(grid,&rect);
    require(rect.right>0 && rect.bottom>0,"Mounted grid has nonzero size");
    HDC dc=CreateCompatibleDC(nullptr);
    BITMAPINFO b{};b.bmiHeader={sizeof(BITMAPINFOHEADER),rect.right,-rect.bottom,1,32,BI_RGB};
    void* bits=nullptr;
    auto bmp=CreateDIBSection(dc,&b,DIB_RGB_COLORS,&bits,nullptr,0);
    require(dc && bmp,"Create offscreen preview bitmap");
    auto old=SelectObject(dc,bmp);
    SendMessageW(grid,WM_PRINTCLIENT,reinterpret_cast<WPARAM>(dc),PRF_CLIENT);
    GdiFlush();
    auto first=static_cast<uint32_t*>(bits);
    std::vector<uint32_t> pixels(first,first+size_t(rect.right)*rect.bottom);
    SelectObject(dc,old);DeleteObject(bmp);DeleteDC(dc);
    return pixels;
}

void testAssetTiles(const fs::path& directory,const fs::path& scratch,const fs::path& fixture) {
    using namespace studio::content;
    TestDesktop desktop;
    TestHost host;
    host.registry=std::make_unique<Registry>(host.modules.load(directory,host));
    const auto project=createProject(scratch/L"Game.ltproject");
    const auto root=project.parent_path()/L"Content";
    createMap(project,root/L"Maps/Test.ltmap");
    host.openProjectFile(project);
    host.selectMode("content.browse");
    auto& mock=host.panels.at(contentPanel);
    const auto& form=browserForm(host);
    mock.folderName=L"Art";
    form.onAction(mock,newFolder);
    require(fs::is_directory(root/L"Art") && mock.values[location]==L"Content/Art","Create and enter content folder");
    mock.folderName=L"../Outside";
    bool rejected=false;
    try {form.onAction(mock,newFolder);} catch (const std::exception&) {rejected=true;}
    require(rejected && !fs::exists(scratch/L"Outside"),"Folder names stay in Content");
    host.assetSource=fixture;
    form.onAction(mock,importFile);
    require(fs::exists(root/L"Art"/fixture.filename()),"Import into current folder");
    form.onAction(mock,back);
    require(mock.values[location]==L"Content" && mock.enabled[forward],"Back to Content");
    form.onAction(mock,forward);
    require(mock.values[location]==L"Content/Art","Forward to Art");
    form.onAction(mock,up);
    mock.setSelectedIndex(typeFilter,1);
    form.onChange(mock,typeFilter);
    require(mock.assetRows.ids.size()==1 && mock.assetRows.cell(mock.assetRows.ids[0],0)==L"Test","Filter maps recursively");
    mock.setText(search,L"CUBE");
    form.onChange(mock,search);
    require(mock.assetRows.ids.empty(),"Name search combines with type");
    mock.setSelectedIndex(typeFilter,0);
    form.onChange(mock,typeFilter);
    require(mock.assetRows.ids.size()==1 && mock.assetRows.cell(mock.assetRows.ids[0],0)==fixture.stem(),"Nested case-insensitive search");
    const auto cube=mock.assetRows.ids[0];
    mock.tableSelection=cube;
    host.execute("content.refresh");
    require(mock.tableSelection==cube,"Refresh preserves selection by asset ID");

    // Exercise the same mounted controls as Studio with an invisible parent, without a GPU.
    struct Owner { HWND window=CreateWindowExW(0,L"STATIC",L"",WS_POPUP,0,0,1000,430,nullptr,nullptr,
                                               GetModuleHandleW(nullptr),nullptr);
                   ~Owner(){if(window) DestroyWindow(window);} } owner;
    require(owner.window!=nullptr,"Hidden owner");
    auto mounted=ui::win32::embed(owner.window,form);
    require(mounted!=nullptr,"Mount real content form");
    host.mountedContent=mounted.get();
    MoveWindow(mounted->window(),0,0,1000,430,FALSE);
    form.onChange(*mounted,search);
    host.execute("content.refresh");
    const auto* controls=dynamic_cast<const NativeControl*>(mounted.get());
    require(controls!=nullptr,"Studio native form adapter");
    HWND list=controls->widgetWindow(assets);
    HWND grid=controls->widgetWindow(assetGrid);
    auto* controller=mounted->tiles(assetGrid);
    require(grid && !IsWindowVisible(grid) && controller && list!=grid,"Real hidden XnWidgets tile view");
    mounted->setText(search,L"CUBE");form.onChange(*mounted,search);
    host.execute("content.refresh");
    const auto fallback=paintGrid(grid);
    const UINT ready=RegisterWindowMessageW(L"LTech27.Studio.AssetPreviewReady");
    MSG msg{};
    const auto limit=GetTickCount64()+3000;
    while (!PeekMessageW(&msg,grid,ready,ready,PM_REMOVE) && GetTickCount64()<limit) Sleep(5);
    require(msg.message==ready,"Worker decoded the embedded Wicked JPEG after first paint");
    DispatchMessageW(&msg);
    require(paintGrid(grid)!=fallback,"Loaded thumbnail replaces the type icon in the native widget");
    auto pt=tilePoint(*mounted,L"cube");
    SendMessageW(grid,WM_LBUTTONDOWN,MK_LBUTTON,MAKELPARAM(pt.x,pt.y));
    SendMessageW(grid,WM_LBUTTONUP,0,MAKELPARAM(pt.x,pt.y));
    require(controller->selectedId()==cube,"Click selects the keyed tile");
    mounted->setSelectedIndex(viewMode,1);form.onChange(*mounted,viewMode);
    require((GetWindowLongPtrW(list,GWL_STYLE)&LVS_TYPEMASK)==LVS_REPORT &&
            mounted->selectedTableRowId(assets)==cube,"Details keeps scene selection");
    mounted->setSelectedIndex(viewMode,0);form.onChange(*mounted,viewMode);
    require(controller->selectedId()==cube,"Tiles restores the same asset");
    for (int i=0;i<36;++i) writeFile(root/(L"Prop"+std::to_wstring(i)+L".dat"),"x",false);
    writeFile(root/L"NoPreview.wiscene","invalid thumbnail",false);
    mounted->setText(search,L"");form.onChange(*mounted,search);
    host.execute("content.refresh");
    auto firstRowCount=[&] {
        RECT r{};GetClientRect(grid,&r);
        int last=0,count=0;
        for (int x=0;x<r.right;x+=4) if (auto id=controls->tileAt(assetGrid,x,12);id && id!=last) {last=id;++count;}
        return count;
    };
    const auto chosen=tilePoint(*mounted,L"Prop1.dat");
    const auto before=controls->tileAt(assetGrid,chosen.x,chosen.y);
    const auto wide=firstRowCount();
    MoveWindow(mounted->window(),0,0,570,430,FALSE);
    require(firstRowCount()<wide && firstRowCount()>=1 && controller->selectedId()==before,"Native tiles reflow while keeping selection");
    writeFile(root/L"AAA.dat","new",false);
    host.execute("content.refresh");
    require(controller->selectedId()==before,"Inserting an earlier sorted item preserves ID");
    // Let the actual popup open and dismiss it on the private desktop.
    const auto contextPoint=tilePoint(*mounted,L"Prop0.dat");
    const int contextId=controls->tileAt(assetGrid,contextPoint.x,contextPoint.y);
    controller->select(before);
    ShowWindow(owner.window,SW_SHOWNOACTIVATE);
    static bool sawActions;
    auto menuTimer=SetTimer(nullptr,0,50,[](HWND,UINT,UINT_PTR,DWORD){
        HWND menuWindow=FindWindowW(L"#32768",nullptr);
        auto menu=reinterpret_cast<HMENU>(SendMessageW(menuWindow,MN_GETHMENU,0,0));
        UINT state=menu?GetMenuState(menu,duplicateItem,MF_BYCOMMAND):UINT(-1);
        sawActions=state!=UINT(-1) && !(state&(MF_DISABLED|MF_GRAYED));
        EndMenu();
    });
    require(menuTimer!=0,"Schedule native menu inspection");
    POINT screen=contextPoint;ClientToScreen(grid,&screen);
    SendMessageW(grid,WM_CONTEXTMENU,reinterpret_cast<WPARAM>(grid),MAKELPARAM(screen.x,screen.y));
    KillTimer(nullptr,menuTimer);
    ShowWindow(owner.window,SW_HIDE);
    require(controller->selectedId()==contextId,"Right-click selects the pointed tile");
    require(sawActions,"Right-click opens the enabled asset actions menu");
    mounted->setText(search,L"NoPreview");form.onChange(*mounted,search);
    require(!controller->selectedId(),"Filter clears removed selection");
    require(!paintGrid(grid).empty(),"Unavailable preview renders using the type icon");
    mounted->setText(search,L"");form.onChange(*mounted,search);
    HWND folderTree=controls->widgetWindow(folders);
    auto dropIntoMaps=[&](bool copy,bool escape) {
        const auto top=TreeView_GetRoot(folderTree);
        TreeView_Expand(folderTree,top,TVE_EXPAND);
        HTREEITEM maps=nullptr;
        for (auto h=TreeView_GetChild(folderTree,top);h;h=TreeView_GetNextSibling(folderTree,h)) {
            wchar_t name[80]{};
            TVITEMW node{};node.hItem=h;node.mask=TVIF_TEXT;node.pszText=name;node.cchTextMax=80;
            TreeView_GetItem(folderTree,&node);
            if (std::wstring(name)==L"Maps") maps=h;
        }
        RECT row{};
        require(maps && TreeView_GetItemRect(folderTree,maps,&row,TRUE),"Destination tree row");
        POINT point{row.left+2,(row.top+row.bottom)/2};
        const HWND parent=grid;
        MapWindowPoints(folderTree,parent,&point,1);
        beginTileDrag(*mounted,L"Prop0.dat");
        const LPARAM where=MAKELPARAM(point.x,point.y);
        SendMessageW(parent,WM_MOUSEMOVE,MK_LBUTTON|(copy?MK_CONTROL:0),where);
        if (escape) SendMessageW(grid,WM_KEYDOWN,VK_ESCAPE,0);
        SendMessageW(parent,WM_LBUTTONUP,copy?MK_CONTROL:0,where);
    };
    dropIntoMaps(false,true);
    require(fs::exists(root/L"Prop0.dat") && !fs::exists(root/L"Maps/Prop0.dat"),"Esc cancels file drag");
    dropIntoMaps(true,false);
    require(fs::exists(root/L"Prop0.dat") && readFile(root/L"Maps/Prop0.dat")=="x","Ctrl-drag copies asset");
    fs::remove(root/L"Maps/Prop0.dat");
    form.onAction(*mounted,up);
    dropIntoMaps(false,false);
    require(!fs::exists(root/L"Prop0.dat") && fs::exists(root/L"Maps/Prop0.dat"),"Drag moves asset to tree folder");
    form.onAction(*mounted,up);
    auto maps=tilePoint(*mounted,L"Maps");
    SendMessageW(grid,WM_LBUTTONDBLCLK,MK_LBUTTON,MAKELPARAM(maps.x,maps.y));
    require(mounted->text(location)==L"Content/Maps","Double-click opens the tile folder");
    tilePoint(*mounted,L"Test");
    SendMessageW(grid,WM_KEYDOWN,VK_RETURN,0);
    require(host.openedMap==root/L"Maps/Test.ltmap","Enter opens selected map");
    host.mountedContent=nullptr;
}

// Drive Studio's real native menus and gestures on a private desktop. Only the
// file chooser and text/confirmation dialogs use deterministic answers.
struct BrowserTestHost : TestHost {
    std::string error;
    std::vector<fs::path> importSources;
    std::vector<fs::path> chooseAssetFiles(const std::wstring& title,const std::wstring& extension) override {
        if (importSources.empty()) return TestHost::chooseAssetFiles(title,extension);
        return importSources;
    }
    void execute(const std::string& command) override {
        auto* mounted=mountedContent;
        const bool dialog=command=="content.item.trash";
        if (dialog) mountedContent=nullptr;
        try {TestHost::execute(command);}
        catch (const std::exception& e) {error=e.what();}
        mountedContent=mounted;
        if (dialog && mounted) TestHost::execute("content.refresh");
    }
};
void choosePopup(HWND window,POINT local,bool tile,content::Action action) {
    static int wanted,ticks;
    static bool found;
    wanted=action;ticks=0;found=false;
    auto timer=SetTimer(nullptr,0,35,[](HWND,UINT,UINT_PTR,DWORD) {
        auto w=FindWindowW(L"#32768",nullptr);
        auto menu=reinterpret_cast<HMENU>(SendMessageW(w,MN_GETHMENU,0,0));
        if (++ticks>24) {EndMenu();return;}
        if (!menu || found) return;
        for (int i=0;i<GetMenuItemCount(menu);++i) {
            const auto child=GetSubMenu(menu,i);
            if (child && GetMenuState(child,wanted,MF_BYCOMMAND)!=UINT(-1)) {
                SendMessageW(w,0x01E5,i,0);
                PostMessageW(w,WM_KEYDOWN,VK_RIGHT,0);
                return;
            }
            if (GetMenuItemID(menu,i)!=UINT(wanted)) continue;
            if (GetMenuState(menu,i,MF_BYPOSITION)&(MF_DISABLED|MF_GRAYED)) {EndMenu();return;}
            found=true;
            SendMessageW(w,0x01E5,i,0); // MN_SELECTITEM selects a popup row by position.
            PostMessageW(w,WM_KEYDOWN,VK_RETURN,0);
            return;
        }
        EndMenu();
    });
    require(timer!=0,"Schedule native context action");
    if (tile) SendMessageW(window,WM_RBUTTONUP,0,MAKELPARAM(local.x,local.y));
    else {
        ClientToScreen(window,&local);
        SendMessageW(window,WM_CONTEXTMENU,reinterpret_cast<WPARAM>(window),MAKELPARAM(local.x,local.y));
    }
    KillTimer(nullptr,timer);
    require(found && ticks<=24,"Enabled command dispatched by native popup");
}
POINT treePoint(HWND tree,const std::wstring& name) {
    const auto top=TreeView_GetRoot(tree);
    TreeView_Expand(tree,top,TVE_EXPAND);
    std::wstring names;
    for (auto h=TreeView_GetChild(tree,top);h;h=TreeView_GetNextSibling(tree,h)) {
        wchar_t label[128]{};
        TVITEMW node{};node.hItem=h;node.mask=TVIF_TEXT;node.pszText=label;node.cchTextMax=128;
        TreeView_GetItem(tree,&node);
        names+=std::wstring(label)+L" ";
        RECT row{};
        if (name==label && TreeView_GetItemRect(tree,h,&row,TRUE)) return {row.left+2,(row.top+row.bottom)/2};
    }
    throw std::runtime_error("Missing destination in folder tree: "+fs::path(name).u8string()+", children: "+fs::path(names).u8string());
}
void testBrowserBatch(const fs::path& directory,const fs::path& scratch,bool menuOnly) {
    using namespace studio::content;
    TestDesktop desktop;
    BrowserTestHost host;
    host.registry=std::make_unique<Registry>(host.modules.load(directory,host));
    const auto project=createProject(scratch/L"Batch.ltproject");
    const auto root=project.parent_path()/L"Content",dest=root/L"Art";
    fs::create_directory(dest);
    auto map=createMap(project,root/L"Maps/Test.ltmap");
    host.openProjectFile(project);
    host.selectMode("content.browse");
    auto& mock=host.panels.at(contentPanel);
    const auto& form=browserForm(host);
    for (auto name:{L"Alpha",L"Beta",L"Gamma"}) {
        mock.folderName=name;
        form.onAction(mock,newPrefab);
    }
    const auto filename=[](std::wstring stem){return fs::path(stem+L".prefab.wiscene");};
    const auto identity=[](fs::path p){return Json::parse(readFile(p.concat(L".ltasset"))).at("id").get<std::string>();};
    const auto a=identity(root/filename(L"Alpha")),b=identity(root/filename(L"Beta"));
    const auto instanceA=map.placePrefab(a,"Alpha",{1,2,3}),instanceB=map.placePrefab(b,"Beta",{4,5,6});
    map.save();
    const auto records=readFile(map.levels.front().file);
    host.openMapFile(map.file);
    struct Owner {HWND window=CreateWindowExW(0,L"STATIC",L"",WS_POPUP,0,0,1000,620,nullptr,nullptr,GetModuleHandleW(nullptr),nullptr);
        ~Owner(){if(window) DestroyWindow(window);}} owner;
    auto mounted=ui::win32::embed(owner.window,form);
    host.mountedContent=mounted.get();
    MoveWindow(mounted->window(),0,0,1000,620,FALSE);
    ShowWindow(mounted->window(),SW_SHOW);
    ShowWindow(owner.window,SW_SHOWNOACTIVATE);
    host.execute("content.refresh");
    auto& native=dynamic_cast<NativeControl&>(*mounted);
    HWND grid=native.widgetWindow(assetGrid),tree=native.widgetWindow(folders);
    auto tiles=mounted->tiles(assetGrid);
    auto point=[&](const std::wstring& label){return tilePoint(*mounted,label,false);};
    auto click=[&](const std::wstring& name,WPARAM modifiers) {
        const auto p=point(name);
        SendMessageW(grid,WM_LBUTTONDOWN,MK_LBUTTON|modifiers,MAKELPARAM(p.x,p.y));
        SendMessageW(grid,WM_LBUTTONUP,modifiers,MAKELPARAM(p.x,p.y));
    };
    auto nameField=[&] {
        HWND edit=GetFocus();
        wchar_t cls[32]{};
        GetClassNameW(edit,cls,32);
        if (!edit || !IsChild(grid,edit) || _wcsicmp(cls,L"Edit"))
            throw std::runtime_error("Expected inline editor, focus="+fs::path(cls).u8string()+", grid visible="+
                std::to_string(IsWindowVisible(grid))+", command error="+host.error);
        RECT rect{};GetWindowRect(edit,&rect);
        MapWindowPoints(nullptr,grid,reinterpret_cast<POINT*>(&rect),2);
        const int x=(rect.left+rect.right)/2;
        const int tile=native.tileAt(assetGrid,x,(rect.top+rect.bottom)/2);
        require(tile && tile==native.tileAt(assetGrid,x,rect.top-8),"Editor is in the caption of the same tile as its icon");
        return edit;
    };
    auto submitName=[&](const wchar_t* name,WPARAM key=VK_RETURN){
        HWND edit=nameField();
        SetWindowTextW(edit,name);
        MSG msg{edit,WM_KEYDOWN,key};
        if (!IsDialogMessageW(mounted->window(),&msg)) SendMessageW(edit,WM_KEYDOWN,key,0);
    };
    if (menuOnly) {
        const auto& navigation=form.content.children.front().children;
        require(navigation.size()==4 && navigation[0].id==back && navigation[1].id==forward &&
                navigation[2].id==up && navigation[3].id==location,"Browser header only contains navigation and current path");
        host.assetSource=scratch/L"sample.custom";
        writeFile(host.assetSource,"asset bytes",false);
        host.importSources={host.assetSource,scratch/L"second.custom"};
        writeFile(host.importSources.back(),"second",false);
        choosePopup(tree,treePoint(tree,L"Art"),false,newFolder);
        require(fs::is_empty(dest),"New folder tile is provisional");
        submitName(L"TreeChild");
        require(fs::is_directory(dest/L"TreeChild"),"New Folder targets the right-clicked tree row");
        require(mounted->text(location)==L"Content/Art","Folder creation keeps its parent open");
        form.onAction(*mounted,up);
        choosePopup(tree,treePoint(tree,L"Art"),false,importFile);
        require(readFile(dest/L"sample.custom")=="asset bytes" && readFile(dest/L"second.custom")=="second",
                "Multi-file import targets the right-clicked tree row");
        form.onAction(*mounted,up);
        choosePopup(grid,point(L"Art"),true,newFolder);
        submitName(L"TileChild");
        require(fs::is_directory(dest/L"TileChild"),"New Folder targets a folder tile");
        const auto child=point(L"TileChild");
        SendMessageW(grid,WM_LBUTTONDBLCLK,MK_LBUTTON,MAKELPARAM(child.x,child.y));
        RECT rect{};GetClientRect(grid,&rect);
        const POINT gap{rect.right/2,rect.bottom-12};
        require(!native.tileAt(assetGrid,gap.x,gap.y),"Point hits empty tile background");
        choosePopup(grid,gap,true,importFile);
        require(readFile(dest/L"TileChild/sample.custom")=="asset bytes","Import from empty grid uses the open folder");
        choosePopup(grid,gap,true,newFolder);
        submitName(L"Cancelled",VK_ESCAPE);
        require(!fs::exists(dest/L"TileChild/Cancelled") && !fs::exists(dest/L"TileChild/New Folder"),"Esc discards a new folder");
        choosePopup(grid,gap,true,newFolder);
        submitName(L"Nested");
        require(fs::is_directory(dest/L"TileChild/Nested") && !fs::exists(root/L"sample.custom"),"Background creates in the open folder");
        click(L"Nested",0);
        SendMessageW(grid,WM_KEYDOWN,VK_F2,0);
        submitName(L"Renamed Folder");
        require(fs::is_directory(dest/L"TileChild/Renamed Folder") && !fs::exists(dest/L"TileChild/Nested"),
                "F2 renames the selected folder and keeps its parent open");
        choosePopup(grid,gap,true,newPrefab);
        const auto objectFolder=dest/L"TileChild";
        const auto original=objectFolder/filename(L"Crate");
        submitName(L"DiscardMe",VK_ESCAPE);
        require(!fs::exists(objectFolder/filename(L"DiscardMe")) && !fs::exists(objectFolder/filename(L"New Prefab")),"Esc discards a new prefab");
        choosePopup(grid,gap,true,newPrefab);
        submitName(L"Crate");
        const auto prefabId=identity(original);
        require(!prefabId.empty(),"Enter publishes the prefab and sidecar together");
        click(L"Crate",0);
        SendMessageW(grid,WM_KEYDOWN,VK_F2,0);
        submitName(L"DiscardMe",VK_ESCAPE);
        require(identity(original)==prefabId && !fs::exists(objectFolder/filename(L"DiscardMe")),"Esc leaves the original prefab and identity intact");
        SendMessageW(grid,WM_KEYDOWN,VK_F2,0);
        submitName(L"../Outside");
        require(nameField() && fs::exists(original),"Invalid name keeps inline editing active");
        writeFile(objectFolder/filename(L"Taken"),"existing content",false);
        submitName(L"Taken");
        require(nameField() && readFile(objectFolder/filename(L"Taken"))=="existing content" && identity(original)==prefabId,
                "A conflicting name leaves the original and the editor intact");
        submitName(L"Ящик");
        require(identity(objectFolder/filename(L"Ящик"))==prefabId && !fs::exists(original),"F2 and Enter preserve prefab ID and compound extension");
        choosePopup(tree,treePoint(tree,L"Art"),false,newDas);
        submitName(L"Pickup");
        require(fs::exists(dest/L"Pickup.das"),"New Asset submenu creates a script in the clicked tree folder");
        host.mountedContent=nullptr;
        return;
    }
    click(L"Alpha",0);const auto anchor=tiles->anchorId();
    click(L"Gamma",MK_SHIFT);
    require(tiles->selectedIds().size()==3 && tiles->anchorId()==anchor,"Shift selects the range from Alpha");
    const auto range=tiles->selectedIds();
    click(L"Gamma",MK_CONTROL);const auto pair=tiles->selectedIds();
    require(pair==std::vector<int>({range[0],range[1]}),"Ctrl toggles Gamma out of the range");
    host.execute("content.refresh");
    require(tiles->selectedIds()==pair,"Refresh retains selected IDs");
    auto drop=[&](bool cancel,bool tileTarget=false) {
        POINT p;
        if (tileTarget) p=point(L"Art");
        else {p=treePoint(tree,L"Art");MapWindowPoints(tree,grid,&p,1);}
        beginTileDrag(*mounted,L"Alpha",false);
        SendMessageW(grid,WM_MOUSEMOVE,MK_LBUTTON,MAKELPARAM(p.x,p.y));
        if (cancel) SendMessageW(grid,WM_KEYDOWN,VK_ESCAPE,0);
        SendMessageW(grid,WM_LBUTTONUP,0,MAKELPARAM(p.x,p.y));
    };
    drop(true);
    require(tiles->selectedIds()==pair && identity(root/filename(L"Alpha"))==a && identity(root/filename(L"Beta"))==b &&
            fs::is_empty(dest),"Esc cancels the entire group drag and keeps selection");
    writeFile(dest/filename(L"Beta"),"occupied",false);
    drop(false);
    require(!host.error.empty() && !fs::exists(dest/filename(L"Alpha")) && identity(root/filename(L"Alpha"))==a &&
            identity(root/filename(L"Beta"))==b,"Conflict on the second member rejects the whole move");
    host.error.clear();fs::remove(dest/filename(L"Beta"));
    HANDLE busy=CreateFileW((root/filename(L"Beta")).c_str(),GENERIC_READ,FILE_SHARE_READ,nullptr,OPEN_EXISTING,0,nullptr);
    require(busy!=INVALID_HANDLE_VALUE,"Hold the second asset open without delete sharing");
    drop(false,true);
    CloseHandle(busy);
    require(!host.error.empty() && fs::is_empty(dest) && identity(root/filename(L"Alpha"))==a && identity(root/filename(L"Beta"))==b,
            "I/O failure on the second file rolls back the first prefab and both metadata files");
    host.error.clear();
    drop(false);
    require(identity(dest/filename(L"Alpha"))==a && identity(dest/filename(L"Beta"))==b &&
            !fs::exists(root/filename(L"Alpha")) && fs::exists(root/filename(L"Gamma")),"Group drop moves both prefab pairs only");
    click(L"Alpha",0);click(L"Beta",MK_CONTROL);
    choosePopup(grid,point(L"Alpha"),true,renameItem);
    submitName(L"Supply");
    require(identity(dest/filename(L"Supply_01"))==a && identity(dest/filename(L"Supply_02"))==b,"Group rename preserves both prefab IDs");
    {
        TestHost check;
        check.registry=std::make_unique<Registry>(check.modules.load(directory,check));
        check.openProjectFile(project);check.openMapFile(map.file);
        const auto& instances=check.map->levels.front().records;
        require(check.resolveAsset(instances.at(instanceA).at("assetId"))==dest/filename(L"Supply_01") &&
                check.resolveAsset(instances.at(instanceB).at("assetId"))==dest/filename(L"Supply_02") &&
                readFile(map.levels.front().file)==records,"Reopening resolves both moved and renamed prefabs at their saved transforms");
    }
    click(L"Supply_01",0);click(L"Supply_02",MK_SHIFT);
    host.map->placePrefab(a,"Unsaved instance",{7,0,1});
    mock.dialogAction=[](ui::Form& form,TestView&){
        const auto& list=form.content.children.at(2).table;
        require(list && list->rows==3,"Trash preview includes saved and unsaved prefab instances");
        bool unsaved=false;
        for (int i=0;i<list->rows;++i) {
            require(list->cell(i,0)==L"Content/Maps/Test.ltmap" && list->cell(i,1)==L"Main","Trash preview identifies map and sublevel");
            unsaved|=list->cell(i,2)==L"Unsaved instance";
        }
        require(unsaved,"Preview resolves the unsaved placement");
        return 1;
    };
    choosePopup(grid,point(L"Supply_02"),true,trashItem);
    require(fs::exists(dest/filename(L"Supply_01")) && fs::exists(dest/filename(L"Supply_02")),"Cancel group delete");
    mock.dialogAction=[](ui::Form&,TestView&){return 2;};
    choosePopup(grid,point(L"Supply_02"),true,trashItem);
    require(!fs::exists(dest/filename(L"Supply_01")) && !fs::exists(dest/filename(L"Supply_02")) &&
            host.resolveAsset(a).empty() && host.resolveAsset(b).empty(),"Group delete removes both assets from the browser");
    TestHost reopened;
    reopened.registry=std::make_unique<Registry>(reopened.modules.load(directory,reopened));
    reopened.openProjectFile(project);reopened.openMapFile(map.file);
    reopened.execute("content.item.restore");
    require(reopened.resolveAsset(a)==dest/filename(L"Supply_01") && reopened.resolveAsset(b)==dest/filename(L"Supply_02"),
            "One restore after restart resolves both original prefab IDs");
    const auto& saved=reopened.map->levels.front().records;
    require(saved.at(instanceA).at("assetId")==a && saved.at(instanceB).at("assetId")==b &&
            readFile(map.levels.front().file)==records && host.error.empty(),"Saved instance IDs, transforms and prefab references are unchanged");
    host.mountedContent=nullptr;
}

void testContentCommands(const fs::path& directory,const fs::path& scratch,const fs::path& templates) {
    using namespace studio::content;
    const auto project=createProject(scratch/L"Workshop.ltproject");
    const auto root=project.parent_path()/L"Content";
    TestHost host;
    host.registry=std::make_unique<Registry>(host.modules.load(directory,host));
    host.openProjectFile(project);
    auto& view=host.panels.at(contentPanel);
    const auto& form=browserForm(host);
    auto invoke=[&](Action action){form.onAction(view,action);};
    auto select=[&](const std::wstring& label) {
        for (auto id:view.assetRows.ids) if (view.assetRows.cell(id,0)==label) {view.tableSelection=id;return;}
        throw std::runtime_error("Expected asset in browser: "+fs::path(label).u8string());
    };
    auto identity=[](fs::path file){return Json::parse(readFile(file.concat(L".ltasset"))).at("id").get<std::string>();};
    auto named=[&](Action action,const wchar_t* name) {view.folderName=name;invoke(action);};
    named(newFolder,L"Арты");
    const auto art=root/L"Арты";
    named(newScene,L"Empty");named(newPrefab,L"Crate");named(newDas,L"Pickup");named(newLua,L"Preview");
    require(readFile(art/L"Empty.wiscene")==readFile(templates/L"Empty.wiscene"),"Real empty Wicked template");
    require(readFile(art/L"Crate.prefab.wiscene")==readFile(templates/L"Prefab.wiscene"),"Real prefab template");
    require(view.assetRows.ids.size()==4 && identity(art/L"Pickup.das")!=identity(art/L"Preview.lua"),"Four visible assets with unique IDs");
    select(L"Crate");
    require(view.assetRows.cell(view.tableSelection,1)==L"Prefab","Prefab shown as distinct type");
    const auto originalId=identity(art/L"Crate.prefab.wiscene");
    invoke(duplicateItem);
    const auto duplicate=art/L"Crate Copy.prefab.wiscene";
    require(fs::exists(duplicate) && identity(duplicate)!=originalId,"Duplicate receives independent ID");
    named(renameItem,L"Lamp.prefab.wiscene");
    const auto lamp=art/L"Lamp.prefab.wiscene";
    const auto lampId=identity(lamp);
    invoke(cutItem);
    form.onAction(view,up);named(newFolder,L"Props");invoke(pasteItem);
    const auto moved=root/L"Props/Lamp.prefab.wiscene";
    require(!fs::exists(lamp) && identity(moved)==lampId,"Cut and paste moves identity and bytes");
    select(L"Lamp");invoke(copyItem);
    form.onAction(view,up);invoke(pasteItem);
    require(identity(root/L"Lamp.prefab.wiscene")!=lampId,"Copy to new folder gets a fresh ID");
    select(L"Props");invoke(duplicateItem);
    require(identity(root/L"Props Copy/Lamp.prefab.wiscene")!=lampId,"Duplicating a folder regenerates child identities");
    form.onAction(view,up);select(L"Props");
    view.dialogAction=[](ui::Form&,TestView&){return 1;};
    invoke(trashItem);require(fs::exists(moved),"Cancel trash");
    view.dialogAction=[](ui::Form&,TestView&){return 2;};
    invoke(trashItem);require(!fs::exists(moved),"Folder moved to project trash");
    // Restore through a fresh project/registry, without any in-memory undo data.
    TestHost restarted;
    restarted.registry=std::make_unique<Registry>(restarted.modules.load(directory,restarted));
    restarted.openProjectFile(project);
    restarted.execute("content.item.restore");
    require(identity(moved)==lampId,"Restore after reopening preserves IDs and directory layout");
    view.dialogAction={};
    host.changed(Change::document);
    select(L"Арты");invoke(openItem);
    select(L"Pickup");
    view.dialogAction=[](ui::Form&,TestView& fields){fields.values[1]=L"options gen2\r\n// Обновлено\r\n";return 3;};
    invoke(openItem);
    require(readFile(art/L"Pickup.das")==u8"options gen2\n// Обновлено\n","Script editor saved UTF-8 preserving LF");
    view.dialogAction={};
    const auto raw=scratch/L"notes.txt";
    writeFile(raw,"source bytes",false);
    host.assetSource=raw;
    form.onAction(view,importFile);
    require(readFile(art/L"notes.txt")=="source bytes","Generic file import into current folder");
    named(newMap,L"Workshop");const auto map=art/L"Workshop.ltmap";
    auto first=openMap(project,map);
    invoke(duplicateItem);
    auto copy=openMap(project,art/L"Workshop Copy.ltmap");
    require(first.manifest.at("id")!=copy.manifest.at("id") && first.levels[0].id!=copy.levels[0].id,
            "Map clone gets its own sublevel and identity");
    select(L"Sublevels");
    bool blocked=false;
    try {named(renameItem,L"Renamed");} catch(const std::exception&){blocked=true;}
    require(blocked && openMap(project,map).levels.size()==1,"Referenced sublevel move cannot break a map");
    form.onAction(view,up);select(L"Арты");invoke(duplicateItem);
    auto folderCopy=openMap(project,root/L"Арты Copy/Workshop.ltmap");
    require(folderCopy.levels[0].id!=first.levels[0].id,"Copied project folder retains valid independent maps");
}

void testReimport(const fs::path& directory,const fs::path& scratch,const fs::path& models) {
    using namespace studio::content;
    const auto project=createProject(scratch/L"Game.ltproject");
    TestHost host;
    host.registry=std::make_unique<Registry>(host.modules.load(directory,host));
    host.openProjectFile(project);
    host.selectMode("content.browse");
    host.assetSource=models/L"cube.wiscene";host.execute("content.import");
    const auto dest=scratch/L"Content/Scenes/cube.wiscene";
    const fs::path meta=fs::path(dest).concat(L".ltasset");
    const auto initial=readFile(dest),metadata=readFile(meta);
    auto& panel=host.panels.at(contentPanel);
    auto execute=[&]{browserForm(host).onAction(panel,reimportItem);};
    host.assetSource.clear();execute();
    require(readFile(dest)==initial && readFile(meta)==metadata,"Cancel preserves both files");
    const auto invalid=scratch/L"broken.wiscene";
    writeFile(invalid,"bad",false);
    host.assetSource=invalid;
    bool rejected=false;try {execute();} catch (const std::exception&) {rejected=true;}
    require(rejected && readFile(dest)==initial && readFile(meta)==metadata,"Invalid staged replacement rolls back");
    host.assetSource=models/L"suzanne.wiscene";
    HANDLE reader=CreateFileW(dest.c_str(),GENERIC_READ,FILE_SHARE_READ,nullptr,OPEN_EXISTING,0,nullptr);
    require(reader!=INVALID_HANDLE_VALUE,"Hold existing archive");
    rejected=false;try {execute();} catch (const std::exception&) {rejected=true;}
    CloseHandle(reader);
    require(rejected && readFile(dest)==initial && readFile(meta)==metadata,"Publication failure preserves existing archive");
    const auto readonlyCopy=scratch/L"source-readonly.wiscene";
    fs::copy_file(host.assetSource,readonlyCopy);
    require(SetFileAttributesW(readonlyCopy.c_str(),FILE_ATTRIBUTE_READONLY),"Make source read-only");
    host.assetSource=readonlyCopy;
    try {execute();}
    catch (...) {SetFileAttributesW(readonlyCopy.c_str(),FILE_ATTRIBUTE_NORMAL);throw;}
    const bool sourceProtected=(GetFileAttributesW(readonlyCopy.c_str())&FILE_ATTRIBUTE_READONLY)!=0;
    SetFileAttributesW(readonlyCopy.c_str(),FILE_ATTRIBUTE_NORMAL);
    require(sourceProtected && !(GetFileAttributesW(dest.c_str())&FILE_ATTRIBUTE_READONLY),"Import preserves source protection and creates an editable copy");
    execute();
    require(readFile(dest)==readFile(host.assetSource) && readFile(meta)==metadata,"Reimport replaces scene and preserves ID");
    checkBrowserScene(host,dest.filename(),true);
    auto legacy=dest.parent_path()/L"Legacy.wiscene";
    fs::copy_file(dest,legacy);
    host.execute("content.refresh");
    for (auto id:panel.assetRows.ids) if (panel.assetRows.cell(id,0)==L"Legacy") panel.tableSelection=id;
    int dialogs=0;
    panel.dialogAction=[&](ui::Form& form,TestView&){
        require(form.title==L"Asset Details","Double-click opens asset details");
        return ++dialogs==1?2:1;
    };
    host.execute("content.openSelection");
    require(dialogs==2 && fs::exists(fs::path(legacy).concat(L".ltasset")),"Legacy asset can be registered explicitly");
}

void testImportPlugins(const fs::path& directory,const fs::path& scratch,const fs::path& wickedContent) {
    using namespace studio::content;
    TestHost host;
    host.registry=std::make_unique<Registry>(host.modules.load(directory,host));
    const auto project=createProject(scratch/L"Workshop.ltproject");
    host.openProjectFile(project);
    auto& view=host.panels.at(contentPanel);
    auto& form=browserForm(host);
    view.folderName=L"Game Art";form.onAction(view,newFolder);
    const auto folder=scratch/L"Content/Game Art";
    auto import=[&](const fs::path& source) {host.assetSource=source;form.onAction(view,importFile);};
    const auto obj=scratch/L"Triangle.OBJ";
    writeFile(obj,"o Triangle\nv 0 0 0\nv 2 0 0\nv 0 1 1\nf 1 2 3\n",false);
    import(obj);
    const auto prefab=folder/L"Triangle.prefab.wiscene";
    const auto bytes=readFile(prefab);
    require(bytes!=readFile(obj) && fs::exists(fs::path(prefab).concat(L".ltasset")),"Model plugin publishes registered Wicked prefab");
    bool conflict=false;try {import(obj);} catch(const std::exception&){conflict=true;}
    require(conflict && bytes==readFile(prefab),"Import collision keeps existing prefab");
    import(wickedContent/L"models/DamagedHelmet.glb");
    require(fs::file_size(folder/L"DamagedHelmet.prefab.wiscene")>1000000,"Native glTF importer embeds textured model resources");
    const auto ply=scratch/L"Треугольник.ply";
    writeFile(ply,"ply\nformat ascii 1.0\nelement vertex 3\nproperty float x\nproperty float y\nproperty float z\nelement face 1\nproperty list uchar int vertex_indices\nend_header\n0 0 0\n1 0 0\n0 1 1\n3 0 1 2\n",false);
    import(ply);
    require(fs::exists(folder/L"Треугольник.prefab.wiscene"),"PLY importer supports a Unicode source path");
    import(wickedContent/L"logo_small.png");
    require(readFile(folder/L"logo_small.dds").substr(0,4)=="DDS ","Texture plugin writes a DDS");
    const auto image=scratch/L"Native.dds";
    fs::copy_file(folder/L"logo_small.dds",image);import(image);
    require(readFile(image)==readFile(folder/image.filename()),"Native DDS is byte-identical");
    require(host.registry->importerFor(L"fx.OGG")->nativeType=="sound","OGG registered by sound plugin");
    auto ogg=wickedContent.parent_path().parent_path()/L"game/librequake/track06.ogg";
    import(ogg);
    require(readFile(ogg)==readFile(folder/ogg.filename()),"Wicked OGG copied without transcoding");
    auto sound=wickedContent/L"models/water.wav";
    import(sound);
    require(readFile(sound)==readFile(folder/sound.filename()),"Native Wicked sound preserved");
    const auto fallback=scratch/L"Design.custom";
    writeFile(fallback,std::string("abc\0xyz",7),false);import(fallback);
    require(readFile(fallback)==readFile(folder/fallback.filename()),"Unsupported asset copied into selected folder");
    const auto bad=scratch/L"Broken.png";
    writeFile(bad,"Not an image",false);
    bool rejected=false;try {import(bad);} catch(const std::exception&){rejected=true;}
    require(rejected && !fs::exists(folder/L"Broken.dds") && !fs::exists(folder/L"Broken.png"),"Failed converter leaves no published file");
    host.openProjectFile(project);
    view.values[search]=L"water";form.onChange(view,search);
    require(view.assetRows.ids.size()==1 && view.assetRows.cell(view.assetRows.ids[0],1)==L"Sound","Reopened catalog shows native sound type");
}

void testPrefabDrop(const fs::path& directory,const fs::path& scratch,const fs::path& wickedContent) {
    using namespace studio::content;
    const auto project=createProject(scratch/L"Workshop.ltproject");
    const auto file=scratch/L"Content/Maps/Gallery.ltmap";
    const auto base=createMap(project,file);
    const auto main=base.levels.front();
    const auto westId=newId();
    const auto relative="Sublevels/"+westId+".ltsegment";
    const auto westFile=file.parent_path()/relative;
    Json world=base.manifest;
    world["segments"].push_back({{"id",westId},{"name","West"},{"file",relative}});
    writeFile(westFile,Json{{"format","ltech.segment"},{"version",1},{"id",westId},{"name","West"},{"extra",17},{"records",Json::object()}}.dump(),false);
    writeFile(file,world.dump(),true);
    const auto manifest=readFile(file),startup=readFile(main.file);
    TestHost host;
    host.registry=std::make_unique<Registry>(host.modules.load(directory,host));
    host.openProjectFile(project);
    auto& mock=host.panels.at(contentPanel);
    auto& form=browserForm(host);
    const auto source=scratch/L"Crate.glb";
    fs::copy_file(wickedContent/L"models/DamagedHelmet.glb",source);
    host.selectMode("content.browse");
    host.assetSource=wickedContent/L"logo_small.png";form.onAction(mock,importFile);
    require(readFile(scratch/L"Content/logo_small.dds").substr(0,4)=="DDS ","Texture imported in the clean project");
    host.assetSource=source;form.onAction(mock,importFile);
    const auto prefab=scratch/L"Content/Crate.prefab.wiscene";
    const auto assetId=Json::parse(readFile(fs::path(prefab).concat(L".ltasset"))).at("id").get<std::string>();
    auto panel=[&](const TestHost& h,int id)->const dock::Panel& {
        for (auto& p:h.registry->plugins()) for(auto& pane:p.panels) if(pane.id==id) return pane;
        throw std::runtime_error("Missing panel");
    };
    struct Owner {HWND window=CreateWindowExW(0,L"STATIC",L"",WS_POPUP,0,0,900,450,nullptr,nullptr,GetModuleHandleW(nullptr),nullptr);
        ~Owner(){if(window) DestroyWindow(window);}} owner;
    auto mounted=ui::win32::embed(owner.window,form);
    MoveWindow(mounted->window(),0,0,900,450,FALSE);
    host.mountedContent=mounted.get();
    host.execute("content.refresh");
    HWND grid=dynamic_cast<NativeControl&>(*mounted).widgetWindow(assetGrid),parent=grid;
    host.dropArea={1000,100,1320,356};
    auto drag=[&](const std::wstring& label,POINT screen,bool cancel) {
        beginTileDrag(*mounted,label);
        ScreenToClient(parent,&screen);
        const auto location=MAKELPARAM(screen.x,screen.y);
        SendMessageW(parent,WM_MOUSEMOVE,MK_LBUTTON,location);
        if (cancel) SendMessageW(grid,WM_KEYDOWN,VK_ESCAPE,0);
        SendMessageW(parent,WM_LBUTTONUP,0,location);
    };
    const POINT screen{1225,208}; // Render body offset (+65,-35) -> grid X=2, Z=1.
    drag(L"Crate",screen,false);
    host.openMapFile(file);
    auto& levels=host.panels.at(levelsPanel);
    levels.tree=2;
    std::get<ui::Form>(panel(host,levelsPanel).content).onChange(levels,1);
    require(host.map->activeLevel==westId && !host.map->dirty(),"Selected West independently of startup");
    drag(L"Crate",screen,true);drag(L"Crate",{1320,193},false);drag(L"Maps",screen,false);
    require(!host.map->dirty(),"Cancelled, outside and non-prefab drops leave the map clean");
    drag(L"Crate",screen,false);
    auto object=host.map->selectedObject;
    auto& outliner=host.panels.at(scenePanel);
    require(host.map->levels[0].records.empty() && !object.empty() && outliner.rows.size()==3 &&
        outliner.rows.back().parent==1 && outliner.rows.back().text==L"Crate" && outliner.tree==outliner.rows.back().id,"Placed and selected under West");
    require(host.registry->execute("map.save") && !host.map->dirty(),"Save command writes pending instance");
    require(readFile(file)==manifest && readFile(main.file)==startup && Json::parse(readFile(westFile)).at("extra")==17,"Only West changed and retained other metadata");
    auto rename=std::get<ui::Form>(panel(host,contentPanel).content);
    host.mountedContent=nullptr;host.execute("content.refresh");
    for (auto id:mock.assetRows.ids) if (mock.assetRows.cell(id,0)==L"Crate") mock.tableSelection=id;
    mock.folderName=L"Supply.prefab.wiscene";rename.onAction(mock,renameItem);
    rename.onAction(mock,cutItem);
    mock.folderName=L"Props";rename.onAction(mock,newFolder);
    rename.onAction(mock,pasteItem);
    TestHost restarted;
    restarted.registry=std::make_unique<Registry>(restarted.modules.load(directory,restarted));
    restarted.openProjectFile(project);restarted.openMapFile(file);
    const auto& record=restarted.map->levels[1].records.at(object);
    require(record.at("position")==Json::array({2,0,1}) && record.at("assetId")==assetId &&
        restarted.resolveAsset(assetId)==prefab.parent_path()/L"Props/Supply.prefab.wiscene","Reopened instance retains position, GUID and resolves the moved textured prefab");
    require(std::holds_alternative<dock::NativePanel>(panel(restarted,topView).content),"Top hosts a Wicked viewport");
    require(!restarted.registry->drop({topView,80,10,320,256},{"prefab",assetId,"Supply"},true),"Viewport header excludes drops");
    require(restarted.registry->drop({topView,80,40,320,256},{"prefab",assetId,"Supply"},true),"Second placement");
    require(restarted.map->levels[0].records.size()==1 && restarted.map->selectedObject!=object,"Separate instance in startup level");
}

void checkGizmoGestures(TestHost& host,HWND top,const std::string& object) {
    const auto record=[&]{return host.map->levels.front().records.at(object);};
    const auto baseline=record();
    RECT rect{};GetClientRect(top,&rect);
    auto mouse=[&](UINT msg,int x,int y) {
        const auto dpi=GetDpiForWindow(top);
        SendMessageW(top,msg,msg==WM_LBUTTONUP?0:MK_LBUTTON,
            MAKELPARAM(rect.right/2+MulDiv(x,dpi,96),rect.bottom/2+MulDiv(y,dpi,96)));
    };
    auto undo=[&] {
        BYTE before[256],pressed[256];
        GetKeyboardState(before);std::copy(std::begin(before),std::end(before),pressed);
        pressed[VK_CONTROL]=0x80;SetKeyboardState(pressed);
        PostMessageW(top,WM_KEYDOWN,'Z',1);
        MSG msg{};
        const bool got=PeekMessageW(&msg,top,WM_KEYDOWN,WM_KEYDOWN,PM_REMOVE)!=0;
        if (got) DispatchMessageW(&msg);
        SetKeyboardState(before);
        require(got && !host.map->canUndo() && record()==baseline,"One native Ctrl+Z restores the original record");
    };
    struct Drag {int key,x,y,endX,endY;};
    for (const Drag drag: {Drag{'W',50,0,96,0},Drag{'E',81,-34,62,-62},Drag{'R',50,0,83,0}}) {
        SetFocus(top);
        SendMessageW(top,WM_KEYDOWN,drag.key,0);
        for (bool cancel:{true,false}) {
            mouse(WM_LBUTTONDOWN,drag.x,drag.y);
            mouse(WM_MOUSEMOVE,(drag.x+drag.endX)/2,(drag.y+drag.endY)/2);
            mouse(WM_MOUSEMOVE,drag.endX,drag.endY);
            const auto& edit=host.levelViews->move;
            require(edit && edit->handle && GetCapture()==top,"Mouse captures an xn_gizmo handle");
            const auto preview=edit->preview;
            require(record()==baseline && !host.map->canUndo(),"Preview does not write history or sublevel data");
            if (drag.key=='W') require(preview.position==Point3{1,0,0},"Move snaps to one metre");
            if (drag.key=='E') require(std::abs(std::abs(preview.rotation[1])-std::sin(3.141592653589793/24))<1e-5,
                "Ring snaps to fifteen degrees");
            if (drag.key=='R') require(std::abs(preview.scale[0]-1.4)<1e-6 && preview.scale[1]==1 && preview.scale[2]==1,
                "Scale snaps in ten-percent increments along one axis");
            if (cancel) SendMessageW(top,WM_KEYDOWN,VK_ESCAPE,0);
            mouse(WM_LBUTTONUP,drag.endX,drag.endY);
            require(!host.levelViews->move && GetCapture()!=top,"Gesture releases mouse capture");
            if (cancel) {
                require(!host.map->dirty() && !host.map->canUndo() && record()==baseline,"Escape discards the entire transform");
            } else {
                const auto t=PrefabTransform::read(record());
                require(t.position==preview.position && t.rotation==preview.rotation && t.scale==preview.scale,
                    "Release commits the exact preview");
                host.map->save();
                require(openMap(host.file,host.map->file).levels.front().records.at(object)==record(),
                    "Transform, instance GUID and prefab link survive reload");
                undo();
                host.map->save();
            }
        }
    }
    SendMessageW(top,WM_KEYDOWN,'W',0);
}

void testLevelViews(const fs::path& directory,const fs::path& scratch,const fs::path& cube) {
    TestDesktop desktop;
    TestHost host;
    auto plugins=host.modules.load(directory,host);
    MenuLocations menus;
    plugins.push_back(workspaceCommands(menus,[]{},host));
    host.registry=std::make_unique<Registry>(std::move(plugins));
    const auto project=createProject(scratch/L"Views.ltproject");
    const auto file=scratch/L"Content/Maps/Perspective.ltmap";
    createMap(project,file);
    const auto asset=newId();
    const auto source=scratch/L"Content/Block.prefab.wiscene";
    fs::copy_file(cube,source);
    writeFile(fs::path(source).concat(L".ltasset"),Json{{"format","ltech.asset"},{"version",1},{"id",asset}}.dump(),false);
    host.openProjectFile(project);
    host.openMapFile(file);
    const auto object=host.map->placePrefab(asset,"Block",{0,0,0});
    host.map->save();
    host.openMapFile(file); // Empty session history and selection.
    require(host.resolveAsset(asset)==source,"Resolve actual Wicked cube");
    auto at=[&] {return host.map->levels.front().records.at(object).at("position").get<std::array<double,3>>();};
    dock::Workspace ws(L"Studio level views test");
    EditorMenus editorMenus(*host.registry,host,menus);
    std::vector<dock::WorkspaceCommand> shortcuts;
    for (const auto* c:host.registry->commands()) if (c->shortcut.key)
        shortcuts.push_back({c->shortcut,[&editorMenus,c]{editorMenus.dispatch(*c);}});
    require(ws.setCommands(std::move(shortcuts)),"Install Studio keyboard shortcuts");
    std::map<int,HWND> ortho;
    std::exception_ptr failure;
    int frames=0;
    for (const auto& plugin:host.registry->plugins()) for (auto panel:plugin.panels) {
        if (panel.id==viewport) {
            auto& native=std::get<dock::NativePanel>(panel.content);
            const auto render=native.onFrame;
            native.onFrame=[&,render](const auto& state) {
                try {
                    render(state);
                    if (++frames!=3) return;
                    auto h=GetDlgItem(static_cast<HWND>(state.handle.view),viewportRenderControl);
                    RECT rect{};GetClientRect(h,&rect);
                    const int cx=rect.right/2,cy=rect.bottom/2;
                    auto click=[&](UINT msg,int x,int y,WPARAM buttons=0){
                        SendMessageW(h,msg,buttons,MAKELPARAM(x,y));
                    };
                    require(!host.map->dirty() && !host.map->canUndo(),"Navigation opens a clean document");
                    int pickX=cx,pickY=cy;
                    for (int dy: {0,-12,12,-36,36,-60,60}) {
                        pickY=cy+dy;
                        click(WM_LBUTTONDOWN,pickX,pickY,MK_LBUTTON);
                        click(WM_LBUTTONUP,pickX,pickY);
                        if (host.map->selectedObject==object) break;
                    }
                    require(host.map->selectedObject==object && host.panels[scenePanel].tree>1,
                            "Perspective ray selects the rendered prefab and its outliner row");
                    checkGizmoGestures(host,ortho.at(topView),object);
                    SetFocus(h);
                    SendMessageW(h,WM_KEYDOWN,'W',0);
                    const auto dip=[&](int n){return MulDiv(n,GetDpiForWindow(h),96);};
                    click(WM_LBUTTONDOWN,cx,cy-dip(52),MK_LBUTTON);
                    click(WM_MOUSEMOVE,cx,cy-dip(215),MK_LBUTTON);
                    require(host.levelViews->move && host.levelViews->move->handle &&
                        host.levelViews->move->preview.position[1]>0,"Perspective drag hits the projected Y arrow");
                    SendMessageW(h,WM_KEYDOWN,VK_ESCAPE,0);
                    click(WM_LBUTTONUP,cx,cy-dip(215));
                    require(!host.map->dirty() && !host.map->canUndo(),"Perspective gizmo cancels cleanly");
                    click(WM_LBUTTONDOWN,pickX,pickY,MK_LBUTTON);
                    click(WM_MOUSEMOVE,pickX+cx/3,pickY,MK_LBUTTON);
                    SendMessageW(h,WM_KEYDOWN,VK_ESCAPE,0);
                    click(WM_LBUTTONUP,pickX+cx/3,pickY);
                    require(!host.map->dirty() && !host.map->canUndo(),"Perspective Esc discarded preview");
                    click(WM_LBUTTONDOWN,pickX,pickY,MK_LBUTTON);
                    click(WM_MOUSEMOVE,pickX+cx/5,pickY,MK_LBUTTON);
                    click(WM_LBUTTONUP,pickX+cx/3,pickY);
                    require(at()!=std::array<double,3>{0,0,0} && at()[1]==0 && host.map->canUndo(),
                            "Perspective drag commits to the horizontal plane");
                    host.execute("edit.undo");
                    require(!host.map->dirty() && !host.map->canUndo(),"Perspective drag has one Undo step");
                    auto send=[&](int pane,dock::InputKind kind,int x,int y){
                        HWND child=ortho.at(pane);
                        RECT area{};GetClientRect(child,&area);
                        POINT p{area.right/2+MulDiv(x-160,GetDpiForWindow(child),96),
                                area.bottom/2+MulDiv(y-128,GetDpiForWindow(child),96)};
                        using K=dock::InputKind;
                        if (kind==K::wheel) ClientToScreen(child,&p);
                        const UINT msg=kind==K::down?WM_LBUTTONDOWN:kind==K::up?WM_LBUTTONUP:
                            kind==K::wheel?WM_MOUSEWHEEL:kind==K::move?WM_MOUSEMOVE:WM_CANCELMODE;
                        SendMessageW(child,msg,kind==K::wheel?MAKEWPARAM(0,WHEEL_DELTA):0,MAKELPARAM(p.x,p.y));
                    };
                    using K=dock::InputKind;
                    // In Left view, screen right is -Z and screen up is +Y.
                    send(leftView,K::down,160,128);send(leftView,K::move,192,96);send(leftView,K::up,224,96);
                    require(at()==std::array<double,3>{0,1,-2},"Left projection changes Y/Z");
                    // From above, -Z is below the horizontal axis; from below, it is above.
                    host.map->selectedObject.clear();
                    send(topView,K::down,160,192);send(topView,K::up,160,192);
                    require(host.map->selectedObject==object,"Top sees the same instance");
                    send(bottomView,K::down,160,64);send(bottomView,K::up,192,64);
                    require(at()==std::array<double,3>{1,1,-2},"Bottom moves X without losing height");
                    send(rightView,K::down,96,96);send(rightView,K::move,192,128);send(rightView,K::cancel,192,128);
                    require(at()==std::array<double,3>{1,1,-2},"Cancelled side drag preserves committed transform");
                    host.execute("edit.undo");
                    require(at()==std::array<double,3>{0,1,-2},"Undo from another view");
                    host.execute("edit.redo");
                    require(at()==std::array<double,3>{1,1,-2},"Redo across views");
                    send(bottomView,K::wheel,160,128);
                    host.map->selectedObject.clear();
                    send(topView,K::down,192,192);send(topView,K::up,192,192);
                    require(host.map->selectedObject==object,"Zooming Bottom preserves Top camera");
                    require(host.registry->drop({viewport,cx,cy,state.width,state.height},{"prefab",asset,"Second"},true),
                            "Drop a second prefab into perspective");
                    require(host.map->levels.front().records.size()==2,"Perspective placement adds one instance");
                    host.execute("edit.undo");
                    require(host.map->levels.front().records.size()==1,"Undo placement keeps earlier moves");
                    require(host.registry->execute("map.save"),"Save edited instance");
                    host.openMapFile(file);
                    require(at()==std::array<double,3>{1,1,-2} && !host.map->dirty() &&
                        host.map->levels.front().records.at(object).at("assetId")==asset,"Reopen preserves position and both IDs");
                    int windows=0;
                    EnumThreadWindows(GetCurrentThreadId(),[](HWND handle,LPARAM p)->BOOL {
                        if (IsWindowVisible(handle)) ++*reinterpret_cast<int*>(p);
                        return TRUE;
                    },reinterpret_cast<LPARAM>(&windows));
                    require(windows>=5,"Five simultaneous native windows");
                    std::cout<<"Five windows; Wicked mesh picking; camera-plane drag; shared ortho edits, Undo, Redo and reopen.\n";
                } catch (...) {failure=std::current_exception();}
                ws.requestClose();
            };
        } else if (panel.id>=topView && panel.id<=rightView) {
            auto& native=std::get<dock::NativePanel>(panel.content);
            const auto create=native.onCreate;
            native.onCreate=[&,id=panel.id,create](const auto& state){
                create(state);
                ortho[id]=GetDlgItem(static_cast<HWND>(state.handle.view),viewportRenderControl);
            };
        } else continue;
        require(ws.addPanel(std::move(panel)),"Register viewport panel");
    }
    dock::WorkspaceEvents events;
    events.onOpened=[&]{
        try {
            for (int id:{topView,bottomView,leftView,rightView}) require(ws.floatPanel(id),"Detach orthographic view");
        } catch (...) {failure=std::current_exception();ws.requestClose();}
    };
    require(ws.run({{viewport,topView,bottomView,leftView,rightView}},events)==0,"Workspace lifecycle");
    if (failure) std::rethrow_exception(failure);
    require(frames>=3,"Perspective presented frames on the isolated desktop");
}

void checkHeaderPaint(HWND pane) {
    RECT bounds{};
    GetClientRect(pane,&bounds);
    const int height=MulDiv(viewportHeaderHeight,GetDpiForWindow(pane),96);
    const int start=MulDiv(175,GetDpiForWindow(pane),96);
    require(bounds.right>start+10 && bounds.bottom>height,"Header has room beyond its selector");
    const HWND form=FindWindowExW(pane,nullptr,L"#32770",nullptr);
    const HWND combo=form?FindWindowExW(form,nullptr,L"ComboBox",nullptr):nullptr;
    require(combo && !FindWindowExW(form,combo,L"ComboBox",nullptr),"One selector in the viewport form");
    RECT field{},body{};
    GetWindowRect(combo,&field);MapWindowPoints(nullptr,pane,reinterpret_cast<POINT*>(&field),2);
    GetWindowRect(GetDlgItem(pane,viewportRenderControl),&body);
    MapWindowPoints(nullptr,pane,reinterpret_cast<POINT*>(&body),2);
    require(field.left>=0 && field.right>field.left && field.top>=0 && field.bottom<=body.top &&
        body.top==height && body.right==bounds.right && body.bottom==bounds.bottom,
        "DPI-scaled selector fits above the entire render surface");
    // Poison the destination so an invalidated but unpainted strip cannot pass as a solid color.
    HDC screen=GetDC(pane),dc=CreateCompatibleDC(screen);
    HBITMAP image=CreateCompatibleBitmap(screen,bounds.right,height);
    auto old=SelectObject(dc,image);
    RECT strip{0,0,bounds.right,height};
    constexpr COLORREF poison=RGB(250,20,190);
    auto brush=CreateSolidBrush(poison);
    FillRect(dc,&strip,brush);
    RedrawWindow(pane,nullptr,nullptr,RDW_INVALIDATE|RDW_ERASE|RDW_ALLCHILDREN|RDW_UPDATENOW);
    SendMessageW(pane,WM_PRINT,reinterpret_cast<WPARAM>(dc),PRF_CLIENT|PRF_ERASEBKGND|PRF_CHILDREN);
    const auto background=GetPixel(dc,start,1);
    bool solid=background!=poison && background!=CLR_INVALID;
    for (int y=1;y<height;y+=3)
        for (int x=start;x<bounds.right;x+=5) solid&=GetPixel(dc,x,y)==background;
    SelectObject(dc,old);
    DeleteObject(brush);DeleteObject(image);DeleteDC(dc);ReleaseDC(pane,screen);
    require(solid,"Viewport must repaint the entire exposed mode strip");
    HIGHCONTRASTW contrast{sizeof(contrast)};
    if (SystemParametersInfoW(SPI_GETHIGHCONTRAST,sizeof(contrast),&contrast,0) &&
        !(contrast.dwFlags&HCF_HIGHCONTRASTON)) {
        const auto color=studioTheme().dark.background;
        require(background==RGB(color>>16,color>>8,color),"Mode strip uses the Studio theme");
    }
}

void testViewportHeaders(const fs::path& directory) {
    TestDesktop desktop;
    TestHost host;
    host.registry=std::make_unique<Registry>(host.modules.load(directory,host));
    dock::Workspace ws(L"Viewport headers");
    std::map<int,HWND> panes;
    for (const auto& plugin:host.registry->plugins()) for (auto item:plugin.panels) {
        const auto id=item.id;
        if (id!=viewport && id!=topView && id!=rightView) continue;
        auto& native=std::get<dock::NativePanel>(item.content);
        const auto create=native.onCreate;
        native.onCreate=[&,id,create](const auto& state){create(state);panes[id]=static_cast<HWND>(state.handle.view);};
        native.onFrame={}; // Only the native chrome participates in this test.
        require(ws.addPanel(std::move(item)),"Register viewport for paint check");
    }
    std::exception_ptr failure;
    dock::WorkspaceEvents events;
    events.onOpened=[&]{
        try {
            require(ws.dockPanel(topView,viewport,dock::Placement::left) &&
                ws.dockPanel(rightView,topView,dock::Placement::bottom),"Arrange three docked cameras");
            auto check=[&]{
                require(panes.size()==3,"Three mounted cameras");
                for (const auto& entry:panes) checkHeaderPaint(entry.second);
            };
            check();
            auto window=GetAncestor(panes.at(viewport),GA_ROOT);
            for (int width:{860,1450,980}) {
                SetWindowPos(window,nullptr,0,0,width,720,SWP_NOMOVE|SWP_NOZORDER|SWP_NOACTIVATE);
                check();
            }
            require(ws.floatPanel(topView),"Float Top");check();
            require(ws.dockPanel(topView,rightView,dock::Placement::top),"Redock Top");check();
            require(ws.setPanelVisible(rightView,false) && ws.setPanelVisible(rightView,true),"Reopen Right");check();
        } catch (...) {failure=std::current_exception();}
        ws.requestClose();
    };
    require(ws.run({{viewport,topView,rightView}},events)==0,"Close paint check");
    if (failure) std::rethrow_exception(failure);
}

void testRenderModes(const fs::path& directory,const fs::path& scratch,const fs::path& model,const fs::path& output) {
    TestDesktop desktop;
    TestHost host;
    host.registry=std::make_unique<Registry>(host.modules.load(directory,host));
    const auto project=createProject(scratch/L"MaterialStudy.ltproject");
    const auto file=scratch/L"Content/Maps/Study.ltmap";
    createMap(project,file);
    const auto asset=newId();
    const auto source=scratch/L"Content/Helmet.prefab.wiscene";
    runWickedWorker(L"model",model,source);
    const auto original=readFile(source);
    writeFile(fs::path(source).concat(L".ltasset"),Json{{"format","ltech.asset"},{"version",1},{"id",asset}}.dump(),false);
    host.openProjectFile(project);host.openMapFile(file);
    host.map->placePrefab(asset,"Helmet",{0,0,0});host.map->save();host.openMapFile(file);
    host.execute("level.grid");
    dock::Workspace ws(L"Viewport shading test");
    fs::create_directories(output);
    std::map<int,HWND> panels;
    int tick=0;
    std::exception_ptr failure;
    auto mode=[&](int pane,RenderMode value){
        auto window=FindWindowExW(panels.at(pane),nullptr,L"#32770",nullptr);
        auto combo=FindWindowExW(window,nullptr,L"ComboBox",nullptr);
        require(window && combo,"Viewport header contains a native mode selector");
        for (const auto& entry:renderModes) if (entry.mode==value) {
            const auto idx=SendMessageW(combo,CB_FINDSTRINGEXACT,-1,reinterpret_cast<LPARAM>(entry.label));
            require(idx!=CB_ERR,"Render mode is available in the native selector");
            SendMessageW(combo,CB_SETCURSEL,idx,0);
            SendMessageW(window,WM_COMMAND,MAKEWPARAM(GetDlgCtrlID(combo),CBN_SELCHANGE),reinterpret_cast<LPARAM>(combo));
        }
    };
    auto capture=[&](int pane,const char* name){
        require(host.viewportBackend->capture(pane,output/name),"Read back Wicked render texture");
    };
    for (const auto& plugin:host.registry->plugins()) for (auto panel:plugin.panels) {
        if (panel.id!=viewport && panel.id!=topView) continue;
        auto& native=std::get<dock::NativePanel>(panel.content);
        auto create=native.onCreate;
        native.onCreate=[&,id=panel.id,create](const auto& s){
            create(s);panels[id]=static_cast<HWND>(s.handle.view);
        };
        require(ws.addPanel(std::move(panel)),"Register comparison view");
    }
    const char* names[]={"wireframe.png","lit.png","unlit.png","detail.png","shaded.png"};
    dock::WorkspaceEvents events;
    events.onOpened=[&]{
        if (!ws.floatPanel(topView)) {failure=std::make_exception_ptr(std::runtime_error("Float top camera"));ws.requestClose();}
    };
    events.onTick=[&]{
        try {
            if (host.viewportBackend->compilingPipelines()) return;
            ++tick;
            if (tick<4) return;
            int idx=(tick-4)/4;
            if (idx<int(renderModes.size())) {
                if ((tick-4)%4==0) mode(viewport,renderModes[idx].mode);
                if ((tick-4)%4==3) {
                    capture(viewport,names[idx]);
                    if (idx==0) capture(topView,"top-wire.png");
                }
            } else if (idx==int(renderModes.size())) {
                if ((tick-4)%4==0) mode(topView,RenderMode::detailLighting);
                if ((tick-4)%4==3) {
                    capture(topView,"top-detail.png");
                    capture(viewport,"shaded-repeat.png");
                    mode(viewport,RenderMode::lit);
                }
            } else if (idx==int(renderModes.size())+1 && (tick-4)%4==3) {
                capture(viewport,"lit-repeat.png");
                mode(topView,RenderMode::shadedUnlit);
                mode(viewport,RenderMode::shadedUnlit);
                const auto render=GetDlgItem(panels.at(viewport),viewportRenderControl);
                SendMessageW(render,WM_RBUTTONDOWN,MK_RBUTTON,MAKELPARAM(100,100));
                SendMessageW(render,WM_MOUSEMOVE,MK_RBUTTON,MAKELPARAM(195,100));
                SendMessageW(render,WM_RBUTTONUP,0,MAKELPARAM(195,100));
            } else if (idx==int(renderModes.size())+2 && (tick-4)%4==3) {
                capture(viewport,"shaded-orbit.png");
                capture(topView,"top-shaded.png");
                require(readFile(output/"top-shaded.png")!=readFile(output/"top-detail.png"),
                    "Shaded Unlit renders independently in an orthographic view");
                require(readFile(output/"shaded-orbit.png")!=readFile(output/"shaded.png"),
                    "Orbit redraws the shaded preview");
                require(!host.map->dirty() && !host.map->canUndo() && readFile(source)==original,
                    "Viewport inspection leaves map history and the source archive unchanged");
                for (int i=0;i<5;++i) for (int j=0;j<i;++j)
                    require(readFile(output/names[i])!=readFile(output/names[j]),"Five distinct GPU images");
                require(readFile(output/"top-wire.png")!=readFile(output/"top-detail.png"),"Orthographic shading changes pixels");
                require(readFile(output/"shaded.png")==readFile(output/"shaded-repeat.png"),
                    "Changing Top mode leaves the perspective pixels identical");
                require(readFile(output/"lit.png")==readFile(output/"lit-repeat.png"),"Returning to Lit restores source shading");
                ws.requestClose();
            }
        } catch (...) {failure=std::current_exception();ws.requestClose();}
    };
    require(ws.run({{viewport,topView}},events)==0,"Exit comparison workspace");
    if (failure) std::rethrow_exception(failure);
}

void testMenus(const fs::path& directory,const fs::path& scratch) {
    TestHost host;
    auto plugins=host.modules.load(directory,host);
    auto locations=host.modules.commandMenus();
    bool exited=false;
    plugins.push_back(workspaceCommands(locations,[&]{exited=true;},host));
    host.registry=std::make_unique<Registry>(std::move(plugins));
    EditorMenus menus(*host.registry,host,locations);
    struct Bar { HMENU value=CreateMenu(); ~Bar(){if(value) DestroyMenu(value);} } bar;
    HMENU view=CreatePopupMenu();
    require(view && AppendMenuW(bar.value,MF_POPUP,reinterpret_cast<UINT_PTR>(view),L"View"),"View menu");
    require(menus.prepend(bar.value) && GetSubMenu(bar.value,2)==view && !menus.invoke(view,0),"Preserve View routing");
    auto caption=[](HMENU menu,int pos) {
        wchar_t label[128]{};
        GetMenuStringW(menu,pos,label,128,MF_BYPOSITION);
        return std::wstring(label);
    };
    auto find=[&](HMENU menu,const std::wstring& label) {
        for (int i=0;i<GetMenuItemCount(menu);++i) if (caption(menu,i)==label) return i;
        throw std::runtime_error("Missing native menu item");
    };
    require(caption(bar.value,0)==L"&File" && caption(bar.value,1)==L"&Edit","English menu order");
    HMENU file=GetSubMenu(bar.value,0),edit=GetSubMenu(bar.value,1);
    const int import=find(file,L"Import Wicked Scene…\tCtrl+I");
    menus.update(file);
    require(GetMenuState(file,import,MF_BYPOSITION)&MF_GRAYED,"No-project import disabled");
    menus.invoke(file,import);
    require(host.assetRequests==0 && host.activeMode()=="level.edit","Disabled menu has no side effects");
    host.openProjectFile(createProject(scratch/L"MenuProject/Game.ltproject"));
    menus.update(file);
    require(!(GetMenuState(file,import,MF_BYPOSITION)&MF_GRAYED),"File import enabled in Level mode");
    require(menus.invoke(file,import) && host.activeMode()=="content.browse" && host.assetRequests==1,"Menu routes to plugin picker");
    menus.update(edit);
    require(GetMenuState(edit,find(edit,L"Copy\tCtrl+C"),MF_BYPOSITION)&MF_GRAYED,"Copy needs focused text");
    require(menus.invoke(file,find(file,L"Exit")) && exited,"Exit dispatch");
}

void testConflicts() {
    auto rejects=[](Plugin p){
        try { Registry registry({std::move(p)}); } catch (const std::runtime_error&) { return true; }
        return false;
    };
    Plugin p;
    p.id="test";
    p.modes={{"mode",L"One"},{"mode",L"Two"}};
    require(rejects(p),"Duplicate mode");
    p.modes.clear();
    p.commands={{"command",L"Tool",0,[]{},{},{},"missing"}};
    require(rejects(p),"Unknown command scope");
    p.commands={{"a",L"A",0,[]{},{},{L'x'}},{"b",L"B",0,[]{},{},{L'X'}}};
    require(rejects(p),"Shortcut collision");
    p.commands.clear();
    p.panels={{1,L"Panel",ui::Form{}},{1,L"Other",ui::Form{}}};
    require(rejects(p),"Panel ID collision");
    p.panels.clear();
    p.commands={{"b",L"B",1,[]{}},{"a",L"A",1,[]{}}};
    p.modes={{"z",L"Z",1},{"c",L"C",1}};
    Registry r({p});
    require(r.mode()=="c" && r.toolbar("c").front()->id=="a","Deterministic order at equal priority");
}
}

int wmain(int argc,wchar_t** argv) {
    try {
        if (argc==3 && std::wstring(argv[1])==L"--viewport-headers") {testViewportHeaders(argv[2]);return 0;}
        if (argc==3 && std::wstring(argv[1])==L"--project-tab") {
            TestHost host;
            host.registry=std::make_unique<Registry>(host.modules.load(argv[2],host));
            testProjectTab(*host.registry);
            return 0;
        }
        if (argc==2 && std::wstring(argv[1])==L"--conflicts") { testConflicts();return 0; }
        const bool import=argc==4 && std::wstring(argv[1])==L"--import";
        const bool assets=argc==4 && std::wstring(argv[1])==L"--assets";
        const bool manage=argc==4 && std::wstring(argv[1])==L"--manage";
        const bool reimport=argc==4 && std::wstring(argv[1])==L"--reimport";
        const bool menus=argc==3 && std::wstring(argv[1])==L"--menus";
        const bool importers=argc==4 && std::wstring(argv[1])==L"--importers";
        const bool place=argc==4 && std::wstring(argv[1])==L"--prefab-drop";
        const bool views=argc==4 && std::wstring(argv[1])==L"--views";
        const bool shading=argc==5 && std::wstring(argv[1])==L"--render-modes";
        const bool batch=argc==3 && std::wstring(argv[1])==L"--browser-batch";
        const bool context=argc==3 && std::wstring(argv[1])==L"--browser-context";
        if (argc!=2 && !import && !menus && !assets && !manage && !reimport && !importers && !place && !views && !shading && !batch && !context) return 2;
        const auto scratch=fs::temp_directory_path()/(L"LTech-Studio-Toolbar-"+std::to_wstring(GetCurrentProcessId())+L"-"+std::to_wstring(GetTickCount64()));
        require(fs::create_directory(scratch),"Create isolated test folder");
        try {
            if (batch || context) testBrowserBatch(argv[2],scratch,context);
            else if (views) testLevelViews(argv[2],scratch,argv[3]);
            else if (shading) testRenderModes(argv[2],scratch,argv[3],argv[4]);
            else if (place) testPrefabDrop(argv[2],scratch,argv[3]);
            else if (importers) testImportPlugins(argv[2],scratch,argv[3]);
            else if (import) testImport(argv[2],scratch,argv[3]);
            else if (manage) testContentCommands(argv[2],scratch,argv[3]);
            else if (reimport) testReimport(argv[2],scratch,argv[3]);
            else if (assets) testAssetTiles(argv[2],scratch,argv[3]);
            else if (menus) testMenus(argv[2],scratch);
            else testToolbar(argv[1],scratch);
        }
        catch (...) { fs::remove_all(scratch);throw; }
        fs::remove_all(scratch);
    } catch (const std::exception& e) { std::cerr<<e.what()<<'\n';return 1; }
}
