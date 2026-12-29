#include "triforge/win32_gpu_preview.hpp"
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <algorithm>
#include <chrono>
#include <thread>
namespace triforge::platform {
namespace {
LRESULT CALLBACK hiddenProc(HWND h,UINT m,WPARAM w,LPARAM l){return DefWindowProcW(h,m,w,l);}
// A dedicated hidden HWND/own DC; no GDI drawing or swap into the visible editor.
class OffscreenWindow final:public engine::IWindow {
public:
    OffscreenWindow(){
        HINSTANCE instance=GetModuleHandleW(nullptr);
        WNDCLASSEXW wc{};wc.cbSize=sizeof(wc);wc.style=CS_OWNDC;wc.lpfnWndProc=hiddenProc;wc.hInstance=instance;wc.lpszClassName=L"TriForgeOffscreenWgl";
        if(!RegisterClassExW(&wc)){
            WNDCLASSEXW existing{};existing.cbSize=sizeof(existing);
            if(GetLastError()!=ERROR_CLASS_ALREADY_EXISTS||!GetClassInfoExW(instance,wc.lpszClassName,&existing)||existing.lpfnWndProc!=hiddenProc)return;
        }
        handle_=CreateWindowExW(WS_EX_TOOLWINDOW,wc.lpszClassName,L"TriForge Offscreen",WS_POPUP,0,0,64,64,nullptr,nullptr,instance,nullptr);
    }
    ~OffscreenWindow() override{if(handle_)DestroyWindow(handle_);}
    engine::WindowBackend backend() const override{return engine::WindowBackend::Win32;}
    bool isOpen() const override{return handle_&&IsWindow(handle_);}
    int width() const override{return 64;}
    int height() const override{return 64;}
    const std::string& title() const override{return title_;}
    void setTitle(const std::string& s) override{title_=s;}
    void requestClose() override{if(handle_){DestroyWindow(handle_);handle_=nullptr;}}
    std::size_t pollEvents(std::vector<engine::Event>&) override{return 0;}
    void* nativeHandle() const override{return handle_;}
private:
    HWND handle_=nullptr;
    std::string title_="TriForge Offscreen";
};
}
struct Win32GpuPreview::Impl {
    OffscreenWindow window;
    engine::RendererHost host{window}; // destroyed before window/context DC
    editor::DirectViewport direct;
    std::vector<std::uint8_t> pixels;
    editor::PreviewDiagnostics diag;
    std::string driver;
    std::thread::id owner=std::this_thread::get_id();
    bool valid=false;
};
Win32GpuPreview::Win32GpuPreview()=default;
Win32GpuPreview::~Win32GpuPreview()=default;
bool Win32GpuPreview::refresh(const editor::Document& doc,int width,int height,const std::optional<editor::OrbitCamera>& camera,const editor::PreviewRenderOptions& options,std::string& error){
    error.clear();if(options.ultra){error="Ultra CPU SSAA mode selected";return false;}
    if(!impl_)impl_=std::make_unique<Impl>();
    auto& p=*impl_;
    if(p.owner!=std::this_thread::get_id()){error="WGL preview must use editor owner thread";return false;}
    auto fail=[&](std::string message){p.valid=false;p.pixels.clear();p.diag={};error=std::move(message);return false;};
    if(!p.window.isOpen())return fail("Could not create hidden Win32 WGL drawable");
    auto start=std::chrono::steady_clock::now();
    auto render=[&](const engine::Scene& scene,engine::Entity cameraId,int w,int h,const engine::RenderSettings& settings){return p.host.renderSceneToTexture(scene,cameraId,w,h,settings);};
    if(!p.direct.refresh(doc,width,height,camera,options,render,error))return fail(error);
    auto d=p.direct.diagnostics();
    if(d.cacheHit&&p.valid&&p.diag.revision==d.revision){p.diag.cacheHit=true;return true;}
    std::vector<std::uint8_t> raw;
    if(!p.host.readTexture(p.direct.texture(),raw,&error))return fail(error.empty()?"WGL texture readback failed":error);
    const auto row=static_cast<std::size_t>(width)*4u;
    if(raw.size()!=row*static_cast<std::size_t>(height))return fail("WGL unexpected texture readback size");
    // GL FBO has lower-left origin; visible GDI compositor expects top-down RGBA.
    if(p.direct.texture().flipY)for(int y=0;y<height/2;++y)
        std::swap_ranges(raw.begin()+static_cast<std::size_t>(y)*row,raw.begin()+static_cast<std::size_t>(y+1)*row,raw.begin()+static_cast<std::size_t>(height-1-y)*row);
    p.pixels=std::move(raw);p.driver=p.host.rendererName();p.diag=d;
    p.diag.renderMilliseconds=std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-start).count();p.valid=true;
    return true;
}
const std::vector<std::uint8_t>& Win32GpuPreview::rgba()const noexcept{static const std::vector<std::uint8_t> empty;return impl_&&impl_->valid?impl_->pixels:empty;}
editor::PreviewDiagnostics Win32GpuPreview::diagnostics()const noexcept{return impl_&&impl_->valid?impl_->diag:editor::PreviewDiagnostics{};}
const std::string& Win32GpuPreview::driver()const noexcept{static const std::string empty;return impl_&&impl_->valid?impl_->driver:empty;}
editor::ViewportHit Win32GpuPreview::pick(double u,double v,std::uint64_t r)const{return impl_&&impl_->valid?impl_->direct.pick(u,v,r):editor::ViewportHit{};}
std::optional<std::array<double,3>> Win32GpuPreview::worldPivot(editor::EntityId e,std::uint64_t r)const{return impl_&&impl_->valid?impl_->direct.worldPivot(e,r):std::nullopt;}
std::optional<editor::TranslationGizmo> Win32GpuPreview::gizmo(editor::EntityId e,std::uint64_t r)const{return impl_&&impl_->valid?impl_->direct.gizmo(e,r):std::nullopt;}
}
