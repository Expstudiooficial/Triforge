#ifdef _WIN32
#include "triforge/local_agent_panel.hpp"
namespace triforge::agent {
namespace {
std::wstring wide(const std::string& s){
    if(s.size()>4096)return {};
    int n=MultiByteToWideChar(CP_UTF8,MB_ERR_INVALID_CHARS,s.data(),static_cast<int>(s.size()),nullptr,0);
    if(n<=0)return {};
    std::wstring out(static_cast<std::size_t>(n),L'\0');
    if(!MultiByteToWideChar(CP_UTF8,MB_ERR_INVALID_CHARS,s.data(),static_cast<int>(s.size()),out.data(),n))return {};
    return out;
}
}
LocalAgentPanel::~LocalAgentPanel(){stop();}
bool LocalAgentPanel::approve(const Descriptor& d,const Json& args){
    auto message=wide("Allow this local AI editor action?\n\n"+d.name+"\n"+d.description+"\n\nArguments:\n"+jsonEncode(args));
    if(message.empty())return false;
    return MessageBoxW(window_,message.c_str(),L"TriForge local AI approval",MB_YESNO|MB_ICONWARNING|MB_DEFBUTTON2)==IDYES;
}
void LocalAgentPanel::start(){
    stop();mode_=Mode::Ask;
    try{
        bridge_=std::make_unique<LiveBridge>(workspace_.document,mode_,
            [this](const Descriptor& d,const Json& j){return approve(d,j);},
            [this](const AuditEntry& e){if(audit_.size()==12)audit_.pop_front();audit_.push_back(e.tool+": "+e.outcome);},
            [this](const Descriptor& d)->std::optional<std::string>{
                if(d.risk!=Risk::Read&&(workspace_.previewActive||workspace_.draftDirty()||
                    workspace_.gizmoDrag||!workspace_.pendingLoadPath.empty()||popupOpen_))
                    return "Editor is in preview, draft, drag or modal state; finish it before AI modifications";
                return {};
            },
            [this](const Descriptor& d){
                workspace_.inspectorSource.reset();workspace_.inspectorDraft.reset();
                workspace_.status="AI action completed: "+d.name;
                // Workspace::unsaved() compares the actual document with the
                // saved ProjectFiles snapshot, so successful edits stay dirty.
            });
        pipe_=std::make_unique<LocalPipe>(*bridge_);
        if(!pipe_->started()){stop();status_="Could not start current-user-only local pipe";return;}
        status_="Local MCP enabled; Ask mode";
    }catch(...){stop();status_="Could not enable local MCP";}
}
void LocalAgentPanel::stop(){
    pipe_.reset();bridge_.reset();mode_=Mode::Ask;status_="Disabled";
}
void LocalAgentPanel::pump(){if(pipe_&&pipe_->started()&&bridge_)bridge_->pump(1);}
void LocalAgentPanel::draw(){
    if(!visible_)return;
    popupOpen_=ImGui::IsPopupOpen(nullptr,ImGuiPopupFlags_AnyPopupId|ImGuiPopupFlags_AnyPopupLevel);
    ImGui::SetNextWindowSize(ImVec2(480,380),ImGuiCond_FirstUseEver);
    ImGui::SetNextWindowPos(ImVec2(35,90),ImGuiCond_FirstUseEver);
    
    const bool running=pipe_&&pipe_->started();
    const char* title=running?"Local AI / MCP [enabled]###TriForgeLocalMcp":"Local AI / MCP [off]###TriForgeLocalMcp";
    if(ImGui::Begin(title,&visible_)){
        ImGui::TextWrapped("Enable only on this computer for a local AI client you trust. Same-account processes with the endpoint can connect. No network listener.");
        ImGui::TextUnformatted(status_.c_str());
        if(!running){
            if(ImGui::Button("Enable local MCP"))start();
        }else{
            if(ImGui::Button("Disable local MCP"))stop();
            else{
                ImGui::SameLine();
                if(ImGui::Button("Copy local endpoint"))ImGui::SetClipboardText(pipe_->endpoint().c_str());
                ImGui::TextWrapped("%s",pipe_->endpoint().c_str());
                int chosen=mode_==Mode::Ask?0:mode_==Mode::Auto?1:2;
                const char* modes[]={"Ask (every edit)","Auto (safe edits)","Full Power (all registered editor edits)"};
                if(ImGui::Combo("Permission mode",&chosen,modes,3)){
                    Mode request=chosen==0?Mode::Ask:chosen==1?Mode::Auto:Mode::FullPower;
                    if(request!=Mode::FullPower||MessageBoxW(window_,L"Full Power allows this local AI client to perform registered destructive editor operations without additional approval. Enable only if you trust the client.",L"TriForge: Full Power",MB_YESNO|MB_ICONWARNING|MB_DEFBUTTON2)==IDYES){
                        mode_=request;bridge_->setMode(mode_);
                        status_="Permission mode changed by editor user";
                    }
                }
                ImGui::TextWrapped("Run triforge_mcp_live.exe --connect <copied endpoint> in your MCP client configuration.");
            }
        }
        ImGui::Separator();ImGui::TextUnformatted("Recent actions (no arguments or API keys)");
        for(auto& line:audit_)ImGui::TextUnformatted(line.c_str());
    }
    ImGui::End();
    if(!visible_)stop();
}
}
#endif
