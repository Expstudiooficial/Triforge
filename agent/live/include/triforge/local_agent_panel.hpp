#pragma once
#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include "triforge/editor_workspace.hpp"
#include "triforge/live_agent_pipe.hpp"
#include <deque>
namespace triforge::agent {
class LocalAgentPanel {
public:
    LocalAgentPanel(editor::Workspace& w,HWND owner):workspace_(w),window_(owner){}
    ~LocalAgentPanel();
    void pump();
    void draw();
    void show() noexcept { visible_=true; }
private:
    void start();
    void stop();
    bool approve(const Descriptor&,const Json&);
    editor::Workspace& workspace_;
    HWND window_;
    std::unique_ptr<LiveBridge> bridge_;
    std::unique_ptr<LocalPipe> pipe_;
    Mode mode_=Mode::Ask;
    bool popupOpen_=false,visible_=false;
    std::string status_="Disabled by default";
    std::deque<std::string> audit_;
};
}
#endif
