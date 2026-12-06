#include "workspace.h"
#include "ui_text.h"
#include <fstream>
#include <algorithm>
#include <cwchar>
#include <iterator>
#include <stdexcept>

namespace editor {
namespace {
void expect(bool yes, const char* message) { if (!yes) throw std::runtime_error(message); }

// Route a queued keystroke through the workspace's native message hook.
// The modifier change affects only this test's GUI thread.
void shortcut(HWND focus,wchar_t key) {
    SetActiveWindow(GetAncestor(focus,GA_ROOT));
    SetFocus(focus);
    expect(GetFocus() == focus,"Shortcut target has no keyboard focus");
    BYTE before[256]{}, down[256]{};
    expect(GetKeyboardState(before) != 0,"Could not read keyboard state");
    std::copy(std::begin(before),std::end(before),std::begin(down));
    down[VK_CONTROL] = 0x80;
    down[VK_SHIFT] = down[VK_MENU] = 0;
    MSG msg{};
    bool translated=false;
    for (int attempt=0;attempt<3 && !translated;++attempt) {
        if (!PostMessageW(focus,WM_KEYDOWN,key,1)) break;
        // Synchronize this thread’s input state before applying the synthetic modifier.
        PeekMessageW(&msg,focus,WM_KEYDOWN,WM_KEYDOWN,PM_NOREMOVE);
        if (!SetKeyboardState(down) || !PeekMessageW(&msg,focus,WM_KEYDOWN,WM_KEYDOWN,PM_REMOVE)) break;
        translated = msg.hwnd==GetAncestor(focus,GA_ROOT) && msg.message>=WM_USER;
    }
    if (translated) DispatchMessageW(&msg);
    SetKeyboardState(before);
    expect(translated,"Workspace did not translate the queued shortcut");
}

// Answer only this UI thread's editor confirmation dialog, using its real buttons.
class Prompt {
public:
    explicit Prompt(int choice) : choice_(choice) {
        hook_ = SetWindowsHookExW(WH_CBT,activate,nullptr,GetCurrentThreadId());
        expect(hook_ != nullptr,"Could not observe the confirmation dialog");
        waiting_ = this;
    }
    ~Prompt() { UnhookWindowsHookEx(hook_); waiting_ = nullptr; }
    int shown = 0;
private:
    static thread_local Prompt* waiting_;
    HHOOK hook_;
    int choice_;
    static LRESULT CALLBACK activate(int code,WPARAM wp,LPARAM lp) {
        if (code == HCBT_ACTIVATE && waiting_) {
            const auto dialog = reinterpret_cast<HWND>(wp);
            wchar_t kind[16]{}, title[64]{};
            GetClassNameW(dialog,kind,int(std::size(kind)));
            GetWindowTextW(dialog,title,int(std::size(title)));
            const HWND button = GetDlgItem(dialog,waiting_->choice_);
            if (button && wcscmp(kind,L"#32770") == 0 && wcscmp(title,L"LTech27 World Editor") == 0) {
                ++waiting_->shown;
                PostMessageW(dialog,WM_COMMAND,MAKEWPARAM(waiting_->choice_,BN_CLICKED),reinterpret_cast<LPARAM>(button));
            }
        }
        return CallNextHookEx(nullptr,code,wp,lp);
    }
};
thread_local Prompt* Prompt::waiting_ = nullptr;

void writeBytes(const std::string& path,const std::string& bytes) {
    std::ofstream out(std::filesystem::u8path(path),std::ios::binary);
    out.write(bytes.data(),bytes.size());
    out.close();
    expect(bool(out),"Could not write the scratch segment");
}
}

void Workspace::checkCommands() {
    const auto main = world_.resolveName("Main");
    if (checkPassed_ || world_.phase(main) != WorldDocument::Ready || perspective_.frames < 2) return;
    const std::string brush = "92518546-fd2b-4613-b7f5-b187032f4189";
    const std::string original = "Box Brush", changed = "Keyboard brush";
    auto modelName = [&]{ return world_.record(brush).value().at("name").get<std::string>(); };
    const auto segment = mapfile::resolve(world_.path(),world_.segments().front().file);
    auto diskName = [&]{ return mapfile::readSegment(segment).records.at(brush).at("name").get<std::string>(); };
    const auto layout = checkFile_.parent_path()/"layout.xndock";
    auto form = ui_.form(Inspector);
    auto viewport = perspective_.window;
    auto primary = GetAncestor(viewport,GA_ROOT);
    perspective_.select(brush);
    inspect();
    expect(ui_.floatPanel(Inspector),"Could not float the inspector for keyboard testing");
    form->focus(Name);
    const auto edit = GetFocus(), floating = GetAncestor(edit,GA_ROOT);
    wchar_t kind[32]{};
    GetClassNameW(edit,kind,int(std::size(kind)));
    expect(_wcsicmp(kind,L"Edit") == 0 && floating != primary,"Inspector name did not receive floating focus");
    RECT before{}, after{};
    GetWindowRect(floating,&before);
    SendMessageW(edit,EM_SETSEL,0,-1);
    SendMessageW(edit,EM_REPLACESEL,TRUE,reinterpret_cast<LPARAM>(L"Keyboard brush"));
    expect(form->text(Name) == wide(changed) && draftId_ == brush && !world_.dirty(),
           "Typing a name should produce an unapplied draft");
    shortcut(edit,L'Z');
    expect(form->text(Name) == wide(original) && modelName() == original && !world_.dirty(),
           "Ctrl+Z in a text field did not undo typing locally");
    shortcut(edit,L'Z');
    expect(form->text(Name) == wide(original),"A second text Undo replayed an undone edit");
    shortcut(edit,L'Y');
    expect(form->text(Name) == wide(changed) && draftId_ == brush && !world_.dirty(),
           "Ctrl+Y in a text field did not redo typing locally");
    {
        Prompt answer(IDCANCEL);
        expect(!ui_.requestClose() && answer.shown == 1,"Cancel must veto exiting with an unapplied name");
    }
    GetWindowRect(floating,&after);
    expect(IsWindow(edit) && ui_.form(Inspector) == form && EqualRect(&before,&after) &&
           form->text(Name) == wide(changed) && perspective_.window == viewport &&
           !std::filesystem::exists(layout),"Cancel changed controls, draft, layout or render target");
    shortcut(edit,L'S');
    expect(modelName() == changed && diskName() == changed && !world_.dirty(),"Ctrl+S did not apply and save the draft");
    shortcut(viewport,L'Z');
    expect(modelName() == original && world_.dirty(),"Ctrl+Z in the viewport did not undo the document");
    shortcut(viewport,L'Y');
    expect(modelName() == changed && !world_.dirty(),"Ctrl+Y in the viewport did not redo the document");
    shortcut(viewport,L'Z');
    shortcut(viewport,L'S');
    expect(diskName() == original && !world_.dirty(),"Ctrl+S from the DX12 child did not save");
    shortcut(viewport,L'Y');
    expect(modelName() == changed && world_.dirty(),"Saving in the viewport cleared redo");
    shortcut(viewport,L'S');
    shortcut(viewport,L'Z');
    {
        Prompt answer(IDCANCEL);
        SendMessageW(primary,WM_CLOSE,0,0);
        expect(answer.shown == 1 && IsWindow(primary) && IsWindow(floating) && world_.dirty() &&
               !std::filesystem::exists(layout),"Closing the primary window lost the dirty session on Cancel");
    }
    {
        Prompt unexpected(IDCANCEL);
        SendMessageW(floating,WM_CLOSE,0,0);
        expect(!unexpected.shown && !IsWindow(floating) && IsWindow(primary) && IsWindow(edit) && world_.dirty(),
               "Closing a floating panel should return its contents to the workspace");
    }
    expect(ui_.floatPanel(Inspector),"Could not float the inspector again");
    form->focus(Name);
    expect(GetFocus() == edit && GetAncestor(edit,GA_ROOT) != primary,"Inspector lost its edit control across docking");
    if (checkMode_ == CheckMode::commands) {
        const auto saved = mapfile::readBytes(segment);
        writeBytes(segment,saved+"\n");
        {
            Prompt answer(IDYES);
            expect(!ui_.requestClose() && answer.shown == 1 && error_.find("conflict") != std::string::npos &&
                   world_.dirty() && IsWindow(edit) && mapfile::readBytes(segment) == saved+"\n",
                   "Failed save should veto exit and preserve the foreign revision");
        }
        error_.clear();
        writeBytes(segment,saved);
    }
    const bool discard = checkMode_ == CheckMode::discard;
    Prompt answer(discard ? IDNO : IDYES);
    shortcut(edit,L'Q');
    expect(answer.shown == 1 && diskName() == (discard ? changed : original) && (discard || !world_.dirty()),
           "Quit from a floating field did not honor Save or Discard");
    checkPassed_ = true;
}
}
