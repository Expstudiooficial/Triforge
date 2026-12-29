// Native Win32 editor. The existing TriForge CPU scene renderer feeds a
// top-down BGRA DIB; no GL/Vulkan/GPU driver is required for this fallback.
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <windowsx.h>
#include "triforge/cpu_imgui_presenter.hpp"
#include "triforge/win32_gpu_preview.hpp"
#include "triforge/editor_workspace.hpp"
#include "triforge/software_viewport.hpp"
#include "triforge/physics_preview.hpp"
#ifdef TRIFORGE_HAS_LIVE_AGENT
#include "triforge/local_agent_panel.hpp"
#endif
#ifdef TRIFORGE_HAS_ADAPTIVE_QUALITY
#include "triforge/adaptive_preview.hpp"
#endif
#include <algorithm>
#include <array>
#include <charconv>
#include <chrono>
#include <cfloat>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <string>
#include <thread>
#include <vector>

using namespace triforge::editor;
using triforge::platform::CpuFrame;
using triforge::platform::CpuTexture;

namespace {
ImGuiKey key(WPARAM k,LPARAM flags) {
    if(k>='A'&&k<='Z')return static_cast<ImGuiKey>(ImGuiKey_A+k-'A');
    if(k>='0'&&k<='9')return static_cast<ImGuiKey>(ImGuiKey_0+k-'0');
    if(k>=VK_F1&&k<=VK_F12)return static_cast<ImGuiKey>(ImGuiKey_F1+k-VK_F1);
    if(k>=VK_NUMPAD0&&k<=VK_NUMPAD9)return static_cast<ImGuiKey>(ImGuiKey_Keypad0+k-VK_NUMPAD0);
    const bool extended=(flags&(1LL<<24))!=0;
    switch(k){
        case VK_TAB:return ImGuiKey_Tab;case VK_LEFT:return ImGuiKey_LeftArrow;
        case VK_RIGHT:return ImGuiKey_RightArrow;case VK_UP:return ImGuiKey_UpArrow;
        case VK_DOWN:return ImGuiKey_DownArrow;case VK_PRIOR:return ImGuiKey_PageUp;
        case VK_NEXT:return ImGuiKey_PageDown;case VK_HOME:return ImGuiKey_Home;
        case VK_END:return ImGuiKey_End;case VK_INSERT:return ImGuiKey_Insert;
        case VK_DELETE:return ImGuiKey_Delete;case VK_BACK:return ImGuiKey_Backspace;
        case VK_SPACE:return ImGuiKey_Space;case VK_RETURN:return extended?ImGuiKey_KeypadEnter:ImGuiKey_Enter;
        case VK_ESCAPE:return ImGuiKey_Escape;case VK_SHIFT:
            return MapVirtualKeyW(static_cast<UINT>((flags>>16)&255),MAPVK_VSC_TO_VK_EX)==VK_RSHIFT?
                ImGuiKey_RightShift:ImGuiKey_LeftShift;
        case VK_CONTROL:return extended?ImGuiKey_RightCtrl:ImGuiKey_LeftCtrl;
        case VK_MENU:return extended?ImGuiKey_RightAlt:ImGuiKey_LeftAlt;
        case VK_LWIN:return ImGuiKey_LeftSuper;case VK_RWIN:return ImGuiKey_RightSuper;
        case VK_APPS:return ImGuiKey_Menu;case VK_OEM_7:return ImGuiKey_Apostrophe;
        case VK_OEM_COMMA:return ImGuiKey_Comma;case VK_OEM_MINUS:return ImGuiKey_Minus;
        case VK_OEM_PERIOD:return ImGuiKey_Period;case VK_OEM_2:return ImGuiKey_Slash;
        case VK_OEM_1:return ImGuiKey_Semicolon;case VK_OEM_PLUS:return ImGuiKey_Equal;
        case VK_OEM_4:return ImGuiKey_LeftBracket;case VK_OEM_5:return ImGuiKey_Backslash;
        case VK_OEM_6:return ImGuiKey_RightBracket;case VK_OEM_3:return ImGuiKey_GraveAccent;
        case VK_CAPITAL:return ImGuiKey_CapsLock;case VK_SCROLL:return ImGuiKey_ScrollLock;
        case VK_NUMLOCK:return ImGuiKey_NumLock;case VK_SNAPSHOT:return ImGuiKey_PrintScreen;
        case VK_PAUSE:return ImGuiKey_Pause;case VK_DECIMAL:return ImGuiKey_KeypadDecimal;
        case VK_DIVIDE:return ImGuiKey_KeypadDivide;case VK_MULTIPLY:return ImGuiKey_KeypadMultiply;
        case VK_SUBTRACT:return ImGuiKey_KeypadSubtract;case VK_ADD:return ImGuiKey_KeypadAdd;
        default:return ImGuiKey_None;
    }
}
struct Context { Context(){ImGui::CreateContext();}~Context(){ImGui::DestroyContext();} };
struct WinState {
    Workspace* workspace=nullptr;CpuFrame frame;bool open=true,smoke=false,tracking=false;
    bool lastPresent=false;int width=1280,height=800;unsigned mouseMask=0;std::string clipboard;
};
void modifiers(ImGuiIO& io){
    io.AddKeyEvent(ImGuiMod_Ctrl,(GetKeyState(VK_CONTROL)&0x8000)!=0);
    io.AddKeyEvent(ImGuiMod_Shift,(GetKeyState(VK_SHIFT)&0x8000)!=0);
    io.AddKeyEvent(ImGuiMod_Alt,(GetKeyState(VK_MENU)&0x8000)!=0);
    io.AddKeyEvent(ImGuiMod_Super,(GetKeyState(VK_LWIN)&0x8000)||(GetKeyState(VK_RWIN)&0x8000));
}
void present(WinState& s,HDC dc){
    if(s.frame.bgra.empty())return;
    BITMAPINFO info{};auto& h=info.bmiHeader;h.biSize=sizeof(BITMAPINFOHEADER);
    h.biWidth=s.frame.width;h.biHeight=-s.frame.height;h.biPlanes=1;h.biBitCount=32;h.biCompression=BI_RGB;
    const auto lines=StretchDIBits(dc,0,0,s.width,s.height,0,0,s.frame.width,s.frame.height,
        s.frame.bgra.data(),&info,DIB_RGB_COLORS,SRCCOPY);
    s.lastPresent=lines!=GDI_ERROR&&lines!=0;
}
LRESULT CALLBACK procedure(HWND hwnd,UINT message,WPARAM wp,LPARAM lp) {
    if(message==WM_NCCREATE){
        const auto* create=reinterpret_cast<CREATESTRUCTW*>(lp);
        SetWindowLongPtrW(hwnd,GWLP_USERDATA,reinterpret_cast<LONG_PTR>(create->lpCreateParams));
        return TRUE;
    }
    auto* s=reinterpret_cast<WinState*>(GetWindowLongPtrW(hwnd,GWLP_USERDATA));
    if(!s)return DefWindowProcW(hwnd,message,wp,lp);
    switch(message){
        case WM_SIZE:s->width=LOWORD(lp);s->height=HIWORD(lp);return 0;
        case WM_GETMINMAXINFO:{
            auto* p=reinterpret_cast<MINMAXINFO*>(lp);p->ptMinTrackSize={900,650};return 0;
        }
        case WM_ERASEBKGND:return 1;
        case WM_PAINT:{PAINTSTRUCT ps{};const auto dc=BeginPaint(hwnd,&ps);if(dc){present(*s,dc);EndPaint(hwnd,&ps);}return 0;}
        case WM_CLOSE:
            if(!s->smoke&&s->workspace&&s->workspace->unsaved()){
                if(MessageBoxW(hwnd,L"Discard unsaved changes and close TriForge?",L"Unsaved changes",
                    MB_YESNO|MB_ICONWARNING|MB_DEFBUTTON2)!=IDYES)return 0;
            }
            DestroyWindow(hwnd);return 0;
        case WM_DESTROY:s->open=false;PostQuitMessage(0);return 0;
        case WM_NCDESTROY:SetWindowLongPtrW(hwnd,GWLP_USERDATA,0);return DefWindowProcW(hwnd,message,wp,lp);
        default:break;
    }
    if(!ImGui::GetCurrentContext())return DefWindowProcW(hwnd,message,wp,lp);
    auto& io=ImGui::GetIO();
    // In smoke mode only the explicit test drives mouse/keyboard input.
    if(s->smoke){
        if(message==WM_SETFOCUS||message==WM_KILLFOCUS)return 0;
        if(message>=WM_MOUSEFIRST&&message<=WM_MOUSELAST)return 0;
        if(message>=WM_KEYFIRST&&message<=WM_KEYLAST)return 0;
    }
    switch(message){
        case WM_MOUSEMOVE:{
            if(!s->tracking){TRACKMOUSEEVENT t{sizeof(t),TME_LEAVE,hwnd,0};s->tracking=TrackMouseEvent(&t)!=FALSE;}
            io.AddMousePosEvent(static_cast<float>(GET_X_LPARAM(lp)),static_cast<float>(GET_Y_LPARAM(lp)));return 0;
        }
        case WM_MOUSELEAVE:s->tracking=false;if(!s->mouseMask)io.AddMousePosEvent(-FLT_MAX,-FLT_MAX);return 0;
        case WM_LBUTTONDOWN:case WM_RBUTTONDOWN:case WM_MBUTTONDOWN:
        case WM_LBUTTONUP:case WM_RBUTTONUP:case WM_MBUTTONUP:{
            const int button=(message==WM_LBUTTONDOWN||message==WM_LBUTTONUP)?0:
                (message==WM_RBUTTONDOWN||message==WM_RBUTTONUP)?1:2;
            const bool down=message==WM_LBUTTONDOWN||message==WM_RBUTTONDOWN||message==WM_MBUTTONDOWN;
            io.AddMousePosEvent(static_cast<float>(GET_X_LPARAM(lp)),static_cast<float>(GET_Y_LPARAM(lp)));
            modifiers(io);io.AddMouseButtonEvent(button,down);
            if(down){if(!s->mouseMask)SetCapture(hwnd);s->mouseMask|=1u<<button;}
            else {s->mouseMask&=~(1u<<button);if(!s->mouseMask&&GetCapture()==hwnd)ReleaseCapture();}
            return 0;
        }
        case WM_CAPTURECHANGED:if(reinterpret_cast<HWND>(lp)!=hwnd){for(int b=0;b<3;++b)if(s->mouseMask&(1u<<b))io.AddMouseButtonEvent(b,false);s->mouseMask=0;}return 0;
        case WM_MOUSEWHEEL:io.AddMouseWheelEvent(0,static_cast<float>(GET_WHEEL_DELTA_WPARAM(wp))/WHEEL_DELTA);return 0;
        case WM_MOUSEHWHEEL:io.AddMouseWheelEvent(-static_cast<float>(GET_WHEEL_DELTA_WPARAM(wp))/WHEEL_DELTA,0);return 0;
        case WM_SETFOCUS:io.AddFocusEvent(true);return 0;
        case WM_KILLFOCUS:io.AddFocusEvent(false);for(int b=0;b<3;++b)io.AddMouseButtonEvent(b,false);
            s->mouseMask=0;if(GetCapture()==hwnd)ReleaseCapture();return 0;
        case WM_KEYDOWN:case WM_KEYUP:case WM_SYSKEYDOWN:case WM_SYSKEYUP:{
            modifiers(io);
            const auto mapped=key(wp,lp);
            if(mapped!=ImGuiKey_None)io.AddKeyEvent(mapped,message==WM_KEYDOWN||message==WM_SYSKEYDOWN);
            // Preserve normal system shortcuts, in particular Alt+F4.
            if(message==WM_SYSKEYDOWN||message==WM_SYSKEYUP)return DefWindowProcW(hwnd,message,wp,lp);
            return 0;
        }
        case WM_CHAR:if(wp>=32&&wp<=0xffff)io.AddInputCharacterUTF16(static_cast<ImWchar16>(wp));return 0;
        case WM_UNICHAR:if(wp==UNICODE_NOCHAR)return TRUE;if(wp>=32&&wp<=0x10ffff)io.AddInputCharacter(static_cast<unsigned>(wp));return 0;
        default:return DefWindowProcW(hwnd,message,wp,lp);
    }
}
struct Window {
    HWND handle=nullptr;
    ~Window(){if(handle&&IsWindow(handle))DestroyWindow(handle);}
};
ImVec2 center(const WidgetBounds& b){return {(b.min.x+b.max.x)*.5f,(b.min.y+b.max.y)*.5f};}
bool savePPM(const std::filesystem::path& path,const CpuFrame& frame){
    std::ofstream out(path,std::ios::binary);out<<"P6\n"<<frame.width<<" "<<frame.height<<"\n255\n";
    for(std::size_t i=0;i<frame.bgra.size();i+=4){const char rgb[]{static_cast<char>(frame.bgra[i+2]),static_cast<char>(frame.bgra[i+1]),static_cast<char>(frame.bgra[i])};out.write(rgb,3);}
    return static_cast<bool>(out);
}
}
int main(int argc,char** argv){
    bool smoke=false;int limit=0;std::string language="en",font;
    std::vector<std::string> localePacks;std::filesystem::path dataDir,screenshot;UpdateSource source;
    for(int i=1;i<argc;++i){
        std::string flag=argv[i];
        if(flag=="--smoke")smoke=true;
        else if(flag=="--frames"&&i+1<argc){
            const std::string n=argv[++i];const auto r=std::from_chars(n.data(),n.data()+n.size(),limit);
            if(r.ec!=std::errc{}||r.ptr!=n.data()+n.size()||limit<1||limit>10000)return 2;
        }else if(flag=="--font"&&i+1<argc)font=argv[++i];
        else if(flag=="--language"&&i+1<argc)language=argv[++i];
        else if(flag=="--locale-pack"&&i+1<argc)localePacks.push_back(argv[++i]);
        else if(flag=="--data-dir"&&i+1<argc)dataDir=std::filesystem::u8path(argv[++i]);
        else if(flag=="--screenshot"&&i+1<argc)screenshot=std::filesystem::u8path(argv[++i]);
        else if(flag=="--update-feed"&&i+1<argc)source.https=argv[++i];
        else if(flag=="--update-manifest"&&i+1<argc)source.local=std::filesystem::u8path(argv[++i]);
        else{std::cerr<<"Usage: TriForge [--smoke] [--frames N] [--screenshot file.ppm] [--language en|sk] [--locale-pack file] [--font file.ttf] [--data-dir path] [--update-feed HTTPS | --update-manifest path]\n";return 2;}
    }
    if(smoke)limit=std::max(limit,12);
    if(!screenshot.empty()&&!limit)return 2;
    if(!source.https.empty()&&!source.local.empty())return 2;

    SetProcessDPIAware();
    Context context;auto& io=ImGui::GetIO();io.IniFilename=nullptr;
    io.BackendPlatformName="TriForge Win32";io.BackendRendererName="TriForge CPU DIB";
    io.BackendFlags|=ImGuiBackendFlags_RendererHasVtxOffset;
    Workspace ws;SoftwareViewport view;triforge::platform::Win32GpuPreview gpuView;bool gpuFailed=false;std::string gpuFailure;PhysicsPreview preview;UpdateChecker updater;PluginHost pluginHost(ws.document);
    ws.page=smoke?WorkspacePage::Scene:WorkspacePage::Home;ws.directAvailable=!smoke;ws.directEnabled=!smoke;ws.cameraNavigationAvailable=true;ws.qualityAvailable=true;ws.editorCamera=OrbitCamera{};
#ifdef TRIFORGE_HAS_ULTRA
    ws.ultraAvailable=true;
#endif
    std::string error;
    if(!smoke||!dataDir.empty()){
        const auto dirs=prepareDataPaths(dataDir.empty()?defaultDataRoot():dataDir,error);
        if(!dirs){std::cerr<<error<<"\n";return 2;}
        const auto project=(dirs->projects/"scene.tfedit").string(),output=(dirs->exports/"scene.tfscene.json").string();
        if(project.size()>=ws.projectPath.size()||output.size()>=ws.exportPath.size()){std::cerr<<"Data path too long\n";return 2;}
        std::snprintf(ws.projectPath.data(),ws.projectPath.size(),"%s",project.c_str());
        std::snprintf(ws.exportPath.data(),ws.exportPath.size(),"%s",output.c_str());
        std::error_code scanError;
        for(std::filesystem::directory_iterator it(dirs->projects,scanError),end; !scanError&&it!=end;it.increment(scanError)){
            if(ws.recentProjects.size()>=10)break;
            std::error_code itemError;
            if(std::filesystem::is_regular_file(it->symlink_status(itemError))&&!itemError&&it->path().extension()==".tfedit"){
                auto path=it->path().string();if(path.size()<ws.projectPath.size())ws.recentProjects.push_back(path);
            }
        }
    }
    for(const auto& path:localePacks){std::ifstream pack(std::filesystem::u8path(path),std::ios::binary);
        if(!pack||!ws.locale.addPack(pack,error)){std::cerr<<"Language pack unavailable: "<<error<<"\n";return 2;}}
    if(!ws.locale.select(language)){std::cerr<<"Unknown language\n";return 2;}
    if(!source.https.empty()||!source.local.empty()){
        ws.checkUpdates=[&](){updater.start(source);ws.updateResult=updater.result();};
        if(!smoke)ws.checkUpdates();
    }
    const auto syncPlugins=[&](){
        ws.activePlugins=pluginHost.plugins();ws.pluginCommands=pluginHost.commands();ws.pluginRenderers=pluginHost.previewRenderers();
        if(std::find(ws.pluginRenderers.begin(),ws.pluginRenderers.end(),ws.selectedPluginRenderer)==ws.pluginRenderers.end())ws.selectedPluginRenderer.clear();
    };
    ws.inspectPluginAction=[&](const std::string& path){std::string problem;ws.pluginCandidate=inspectPlugin(path,problem);ws.pluginStatus=ws.pluginCandidate?"Plugin inspected; review trust before loading":problem;};
    ws.loadPluginAction=[&](){if(ws.pluginCandidate&&!ws.previewActive){auto manifest=*ws.pluginCandidate;std::string problem;
        if(pluginHost.load(manifest,true,problem)){ws.pluginStatus="Plugin loaded";ws.pluginCandidate.reset();}else ws.pluginStatus=problem;syncPlugins();}};
    ws.unloadPluginAction=[&](){if(!ws.previewActive){std::string problem;ws.pluginStatus=pluginHost.unloadLast(problem)?"Plugin unloaded":problem;syncPlugins();}};
    ws.invokePluginAction=[&](const std::string& id){if(!ws.previewActive){std::string problem;
        if(ws.draftDirty()){ws.pluginStatus="Apply or reset inspector draft before plugin command";return;}
        ws.pluginStatus=pluginHost.invoke(id,problem)?"Plugin command completed":problem;syncPlugins();}};
    const auto syncPreview=[&](){ws.previewActive=preview.active();ws.previewPaused=preview.paused();ws.previewSteps=preview.steps();};
    ws.previewCommand=[&](PreviewCommand command){
        std::string problem;
        switch(command){
            case PreviewCommand::Start:ws.status=preview.start(ws.document,problem)?"Physics preview started (edit scene locked)":problem;break;
            case PreviewCommand::PauseResume:preview.pause(!preview.paused());ws.status=preview.paused()?"Physics preview paused":"Physics preview resumed";break;
            case PreviewCommand::Step:if(!preview.singleStep(problem))ws.status=problem;break;
            case PreviewCommand::Stop:preview.stop();ws.status="Physics preview stopped; project unchanged";break;
        }
        syncPreview();
    };

    if(font.empty()){
        char path[MAX_PATH]{};
        const auto n=GetWindowsDirectoryA(path,MAX_PATH);
        if(n>0&&n<MAX_PATH)font=(std::filesystem::path(path)/"Fonts"/"segoeui.ttf").string();
        if(!std::filesystem::is_regular_file(font))font.clear();
        // Dear ImGui's built-in font covers basic Latin only. Use a host-installed
        // font for selectable Slovak/Czech text instead of redistributing it.
    }
    static const ImWchar latinRanges[]={0x0020,0x024f,0x2000,0x206f,0x20a0,0x20cf,0};
    ImFontGlyphRangesBuilder rangeBuilder;rangeBuilder.AddRanges(latinRanges);
    const auto localizedGlyphs=ws.locale.glyphText();rangeBuilder.AddText(localizedGlyphs.c_str());
    ImVector<ImWchar> ranges;rangeBuilder.BuildRanges(&ranges);
    if(!font.empty()){
        if(!io.Fonts->AddFontFromFileTTF(font.c_str(),15,nullptr,ranges.Data)){std::cerr<<"Could not open font\n";return 2;}
    }else if(language!="en"){std::cerr<<"A Latin Extended font is required; supply --font\n";return 2;}
    unsigned char* atlas=nullptr;int aw=0,ah=0;
    io.Fonts->GetTexDataAsRGBA32(&atlas,&aw,&ah);io.Fonts->SetTexID(1);
    applyEditorTheme();

    WinState state;state.smoke=smoke;state.workspace=&ws;
    WNDCLASSEXW wc{};wc.cbSize=sizeof(wc);wc.hInstance=GetModuleHandleW(nullptr);wc.lpfnWndProc=procedure;
    wc.hCursor=LoadCursorW(nullptr,IDC_ARROW);wc.hIcon=LoadIconW(wc.hInstance,MAKEINTRESOURCEW(101));wc.hIconSm=wc.hIcon;wc.lpszClassName=L"TriForgeEditorWin32";
    if(!RegisterClassExW(&wc)){std::cerr<<"Could not register Win32 window\n";return 3;}
    Window window;RECT rect{0,0,1280,800};AdjustWindowRect(&rect,WS_OVERLAPPEDWINDOW,FALSE);
    window.handle=CreateWindowExW(0,wc.lpszClassName,L"TriForge Editor | Exp_studio",WS_OVERLAPPEDWINDOW|WS_VISIBLE,
        CW_USEDEFAULT,CW_USEDEFAULT,rect.right-rect.left,rect.bottom-rect.top,nullptr,nullptr,wc.hInstance,&state);
    if(!window.handle){std::cerr<<"Could not create native Win32 window\n";return 3;}
    #ifdef TRIFORGE_HAS_LIVE_AGENT
    triforge::agent::LocalAgentPanel localAgent(ws,window.handle);
    ws.openAgentPanel=[&](){localAgent.show();};
#endif
    auto& platform=ImGui::GetPlatformIO();
    platform.Platform_ClipboardUserData=&state;
    platform.Platform_GetClipboardTextFn=[](ImGuiContext*)->const char*{
        auto& current=*static_cast<WinState*>(ImGui::GetPlatformIO().Platform_ClipboardUserData);
        current.clipboard.clear();
        if(!OpenClipboard(nullptr))return "";
        if(auto handle=GetClipboardData(CF_UNICODETEXT)){
            if(auto* w=static_cast<const wchar_t*>(GlobalLock(handle))){
                const auto max=GlobalSize(handle)/sizeof(wchar_t);
                std::size_t n=0;while(n<max&&n<=1'048'576&&w[n])++n;
                if(n<max&&n<=1'048'576){
                    const auto size=WideCharToMultiByte(CP_UTF8,WC_ERR_INVALID_CHARS,w,static_cast<int>(n),nullptr,0,nullptr,nullptr);
                    if(size>0){current.clipboard.resize(static_cast<std::size_t>(size));WideCharToMultiByte(CP_UTF8,WC_ERR_INVALID_CHARS,w,static_cast<int>(n),current.clipboard.data(),size,nullptr,nullptr);}
                }GlobalUnlock(handle);
            }
        }
        CloseClipboard();return current.clipboard.c_str();
    };
    platform.Platform_SetClipboardTextFn=[](ImGuiContext*,const char* text){
        if(!text)return;
        const int chars=MultiByteToWideChar(CP_UTF8,MB_ERR_INVALID_CHARS,text,-1,nullptr,0);
        if(chars<1||chars>1'048'576)return;
        auto mem=GlobalAlloc(GMEM_MOVEABLE,static_cast<std::size_t>(chars)*sizeof(wchar_t));
        if(!mem)return;
        if(auto* w=static_cast<wchar_t*>(GlobalLock(mem))){
            const auto converted=MultiByteToWideChar(CP_UTF8,MB_ERR_INVALID_CHARS,text,-1,w,chars);GlobalUnlock(mem);
            if(converted&&OpenClipboard(GetActiveWindow())){
                if(EmptyClipboard()&&SetClipboardData(CF_UNICODETEXT,mem))mem=nullptr;
                CloseClipboard();
            }
        }
        if(mem)GlobalFree(mem);
    };

#ifdef TRIFORGE_HAS_ADAPTIVE_QUALITY
    ws.adaptiveAvailable=true;triforge::runtime::AdaptiveQuality adaptive;bool wasAuto=false;
#endif
    const auto initial=ws.document.entities().size();int presented=0;
    WorkspaceFrameInfo bounds;std::vector<std::uint8_t> initialPixels,createdPixels,restoredPixels;
    auto last=std::chrono::steady_clock::now(),deadline=last+std::chrono::seconds(90);
    for(;state.open&&(!limit||presented<limit);){
        MSG message;
        while(PeekMessageW(&message,nullptr,0,0,PM_REMOVE)){
            if(message.message==WM_QUIT){state.open=false;break;}
            TranslateMessage(&message);DispatchMessageW(&message);
        }
        if(!state.open)break;
#ifdef TRIFORGE_HAS_LIVE_AGENT
        if(!smoke)localAgent.pump();
#endif
        if(smoke&&std::chrono::steady_clock::now()>deadline){std::cerr<<"Smoke timed out\n";return 1;}
        if(state.width<1||state.height<1){std::this_thread::sleep_for(std::chrono::milliseconds(25));continue;}
        // The compositor bounds memory; refuse oversized client windows instead
        // of attempting an unbounded allocation.
        if(state.width>8192||state.height>8192||std::uint64_t(state.width)*state.height>16'777'216){
            std::cerr<<"Client size exceeds the CPU presentation safety limit\n";return 1;
        }
        if(updater.poll()){ws.updateResult=updater.result();if(ws.updateResult.state==UpdateState::Available)ws.updatePrompt=true;}
        if(smoke){
            if(presented==2){const auto p=center(bounds.addCube);io.AddMousePosEvent(p.x,p.y);}
            if(presented==3)io.AddMouseButtonEvent(0,true);
            if(presented==4)io.AddMouseButtonEvent(0,false);
            if(presented==6){if(ws.document.entities().size()!=initial+1){std::cerr<<"Smoke create failed\n";return 1;}const auto p=center(bounds.undo);io.AddMousePosEvent(p.x,p.y);}
            if(presented==7)io.AddMouseButtonEvent(0,true);
            if(presented==8)io.AddMouseButtonEvent(0,false);
            if(presented==10&&ws.document.entities().size()!=initial){std::cerr<<"Smoke undo failed\n";return 1;}
        }
        const auto now=std::chrono::steady_clock::now();
        const auto elapsed=std::chrono::duration<double>(now-last).count();last=now;
        if(!preview.advance(elapsed,error))ws.status=error;
        syncPreview();
        const auto& document=preview.document()?*preview.document():ws.document;
        auto profile=qualityProfile(ws.previewQuality,ws.previewExposure,ws.previewPost);
#ifdef TRIFORGE_HAS_ADAPTIVE_QUALITY
        const bool automatic=ws.previewQuality==PreviewQuality::Auto&&ws.selectedPluginRenderer.empty();
        if(automatic){
            if(!wasAuto)adaptive.reset();profile=adaptivePreviewProfile(adaptive,ws.previewExposure,ws.previewPost);
            ws.adaptiveTier=triforge::runtime::qualityTierName(adaptive.stats().tier);
            ws.adaptiveAverageMs=adaptive.stats().averageMilliseconds;ws.adaptiveTargetMs=adaptive.stats().targetMilliseconds;
            ws.adaptiveSamples=adaptive.stats().accepted;
        }wasAuto=automatic;
#endif
        std::array<CpuTexture,2> textures{{{1,aw,ah,{atlas,std::size_t(aw)*ah*4}},{}}};
        bool rendered=false;
        if(!ws.selectedPluginRenderer.empty()){
            const auto* pluginFrame=pluginHost.renderPreview(ws.selectedPluginRenderer,document,profile.width,profile.height,ws.editorCamera,profile.rendering,error);
            if(pluginFrame){
                textures[1]={2,pluginFrame->width,pluginFrame->height,pluginFrame->rgba};
                ws.viewportLabel=ws.selectedPluginRenderer;ws.previewDiagnostics.reset();
                ws.viewportPick={};ws.viewportGizmo={};ws.viewportFocus={};rendered=true;
            }
        }else{
            if(!ws.directEnabled){gpuFailed=false;gpuFailure.clear();}
            if(ws.directEnabled&&!gpuFailed&&!profile.rendering.ultra){
                if(gpuView.refresh(document,profile.width,profile.height,ws.editorCamera,profile.rendering,error)){
                    const auto d=gpuView.diagnostics();const auto revision=d.revision;
                    textures[1]={2,d.width,d.height,gpuView.rgba()};ws.previewDiagnostics=d;
                    ws.viewportLabel="OpenGL WGL | "+gpuView.driver();
                    ws.viewportPick=[&gpuView,revision](double u,double v){return gpuView.pick(u,v,revision);};
                    ws.viewportGizmo=[&gpuView,revision](EntityId id){return gpuView.gizmo(id,revision);};
                    ws.viewportFocus=[&gpuView,revision](EntityId id){return gpuView.worldPivot(id,revision);};rendered=true;
                }else{gpuFailed=true;gpuFailure=error;}
            }
            if(!rendered&&view.refresh(document,profile.width,profile.height,error,ws.editorCamera,profile.rendering)){
            const auto& f=view.frame();textures[1]={2,f.width,f.height,f.rgba};
            const auto revision=f.revision;ws.previewDiagnostics=view.diagnostics();
            ws.viewportLabel=std::string(ws.locale.text("CPU scene preview"))+" | Win32 DIB";
            if(ws.directEnabled&&gpuFailed&&!profile.rendering.ultra)ws.viewportLabel+=" (WGL unavailable: "+gpuFailure+")";
            ws.viewportPick=[&view,revision](double u,double v){return view.pick(u,v,revision);};
            ws.viewportGizmo=[&view,revision](EntityId id){return view.translationGizmo(id,revision);};
            ws.viewportFocus=[&view,revision](EntityId id){return view.worldPivot(id,revision);};rendered=true;
            if(smoke&&presented==0)initialPixels=f.rgba;
            if(smoke&&presented==6)createdPixels=f.rgba;
            if(smoke&&presented==10)restoredPixels=f.rgba;
            }
        }
        ws.viewportFlipY=false;ws.viewportTexture=rendered?2:0;
        ws.viewportTextureSize=rendered?ImVec2{static_cast<float>(textures[1].width),static_cast<float>(textures[1].height)}:ImVec2{};
        if(!rendered){ws.previewDiagnostics.reset();ws.viewportLabel=error;ws.viewportPick={};ws.viewportGizmo={};ws.viewportFocus={};}
        if(smoke&&!rendered){std::cerr<<"Scene preview failed: "<<error<<"\n";return 1;}
        io.DeltaTime=std::clamp(static_cast<float>(elapsed),.001f,.1f);
        io.DisplaySize={static_cast<float>(state.width),static_cast<float>(state.height)};
        ImGui::NewFrame();bounds=drawEditorWorkspace(ws);
#ifdef TRIFORGE_HAS_LIVE_AGENT
        if(!smoke)localAgent.draw();
#endif
        ImGui::Render();
        if(!triforge::platform::composeImGui(*ImGui::GetDrawData(),textures,state.frame)){
            std::cerr<<"CPU UI compositor rejected frame\n";return 1;
        }
        if(!screenshot.empty()&&presented+1==limit&&!savePPM(screenshot,state.frame)){std::cerr<<"Screenshot failed\n";return 1;}
        state.lastPresent=false;InvalidateRect(window.handle,nullptr,FALSE);UpdateWindow(window.handle);
        if(!state.lastPresent){std::cerr<<"Native Win32 presentation failed\n";return 1;}
#ifdef TRIFORGE_HAS_ADAPTIVE_QUALITY
        if(automatic&&rendered&&ws.previewDiagnostics){
            const auto duration=std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-now).count();
            adaptive.observe({static_cast<std::uint64_t>(presented+1),duration,!ws.previewDiagnostics->cacheHit});
        }
#endif
        ++presented;
        std::this_thread::sleep_until(now+std::chrono::milliseconds(16));
    }
    if(smoke){
        if(presented<11||initialPixels.empty()||initialPixels==createdPixels||restoredPixels!=initialPixels){
            std::cerr<<"Win32 smoke scene pixel checks failed\n";return 1;
        }
        std::cout<<"PASS Win32 DIB presentation, editor create/undo, changed and exact restored CPU scene pixels\n";
    }
    std::cout<<"TriForge Windows editor frames: "<<presented<<" (CPU scene + DIB UI)\n";return 0;
}
