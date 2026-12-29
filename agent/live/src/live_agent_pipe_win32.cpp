#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <sddl.h>
#include <bcrypt.h>
#include "triforge/live_agent_pipe.hpp"
#include <array>
#include <atomic>
#include <cstdint>
#include <vector>
namespace triforge::agent {
namespace {
constexpr DWORD requestMax=65536,responseMax=1u<<20,ioTimeout=5000;
struct Handle {
    HANDLE value=INVALID_HANDLE_VALUE;
    Handle()=default;
    explicit Handle(HANDLE h):value(h){}
    Handle(const Handle&)=delete;Handle& operator=(const Handle&)=delete;
    ~Handle(){if(valid())CloseHandle(value);}
    bool valid()const{return value&&value!=INVALID_HANDLE_VALUE;}
};
constexpr const char* prefix="\\\\.\\pipe\\TriForge-";
std::string error(const char* m){return "{\"ok\":false,\"text\":"+jsonString(m)+"}";}
bool validEndpoint(const std::string& s){
    std::string p=prefix;if(s.size()!=p.size()+32||s.compare(0,p.size(),p)!=0)return false;
    for(std::size_t i=p.size();i<s.size();++i)if(!((s[i]>='0'&&s[i]<='9')||(s[i]>='a'&&s[i]<='f')))return false;
    return true;
}
std::wstring wide(const std::string& s){return {s.begin(),s.end()};}
std::string endpointId(){
    std::array<unsigned char,16> bytes{};
    if(BCryptGenRandom(nullptr,bytes.data(),static_cast<ULONG>(bytes.size()),BCRYPT_USE_SYSTEM_PREFERRED_RNG)<0)return {};
    const char* hex="0123456789abcdef";std::string name=prefix;
    for(auto b:bytes){name+=hex[b>>4];name+=hex[b&15];}return name;
}
struct UserSecurity {
    PSECURITY_DESCRIPTOR descriptor=nullptr;
    ~UserSecurity(){if(descriptor)LocalFree(descriptor);}
    bool init(){
        HANDLE raw=nullptr;if(!OpenProcessToken(GetCurrentProcess(),TOKEN_QUERY,&raw))return false;
        Handle token(raw);DWORD bytes=0;
        GetTokenInformation(token.value,TokenUser,nullptr,0,&bytes);
        if(!bytes||bytes>65536)return false;
        std::vector<unsigned char> data(bytes);
        if(!GetTokenInformation(token.value,TokenUser,data.data(),bytes,&bytes))return false;
        auto user=reinterpret_cast<TOKEN_USER*>(data.data());LPWSTR sid=nullptr;
        if(!ConvertSidToStringSidW(user->User.Sid,&sid))return false;
        std::wstring sddl=L"D:P(A;;GA;;;";sddl+=sid;sddl+=L")";LocalFree(sid);
        return ConvertStringSecurityDescriptorToSecurityDescriptorW(sddl.c_str(),SDDL_REVISION_1,&descriptor,nullptr)!=FALSE;
    }
};
bool finish(HANDLE pipe,HANDLE stop,OVERLAPPED& ov,DWORD& bytes,DWORD timeout){
    DWORD result=WAIT_FAILED;
    if(stop){HANDLE handles[]{stop,ov.hEvent};result=WaitForMultipleObjects(2,handles,FALSE,timeout);if(result==WAIT_OBJECT_0+1)return GetOverlappedResult(pipe,&ov,&bytes,FALSE)!=FALSE;}
    else{result=WaitForSingleObject(ov.hEvent,timeout);if(result==WAIT_OBJECT_0)return GetOverlappedResult(pipe,&ov,&bytes,FALSE)!=FALSE;}
    // The operation may complete concurrently. Wait for cancellation or
    // completion before the stack OVERLAPPED and buffer disappear.
    CancelIoEx(pipe,&ov);GetOverlappedResult(pipe,&ov,&bytes,TRUE);return false;
}
bool transfer(HANDLE pipe,HANDLE stop,void* data,DWORD len,bool write,DWORD timeout){
    auto* p=static_cast<unsigned char*>(data);
    while(len){
        if(stop&&WaitForSingleObject(stop,0)==WAIT_OBJECT_0)return false;
        Handle event(CreateEventW(nullptr,TRUE,FALSE,nullptr));if(!event.valid())return false;
        OVERLAPPED ov{};ov.hEvent=event.value;DWORD count=0;
        const BOOL immediate=write?WriteFile(pipe,p,len,&count,&ov):ReadFile(pipe,p,len,&count,&ov);
        if(!immediate&&(GetLastError()!=ERROR_IO_PENDING||!finish(pipe,stop,ov,count,timeout)))return false;
        if(!count||count>len)return false;
        p+=count;len-=count;
    }
    return true;
}
bool put(HANDLE pipe,HANDLE stop,std::string& data,DWORD cap,DWORD timeout){
    if(data.empty()||data.size()>cap)return false;
    auto n=static_cast<std::uint32_t>(data.size());
    std::array<unsigned char,4> length{static_cast<unsigned char>(n),static_cast<unsigned char>(n>>8),static_cast<unsigned char>(n>>16),static_cast<unsigned char>(n>>24)};
    return transfer(pipe,stop,length.data(),4,true,timeout)&&transfer(pipe,stop,data.data(),n,true,timeout);
}
bool get(HANDLE pipe,HANDLE stop,std::string& data,DWORD cap,DWORD timeout){
    std::array<unsigned char,4> length{};
    if(!transfer(pipe,stop,length.data(),4,false,timeout))return false;
    auto n=std::uint32_t(length[0])|(std::uint32_t(length[1])<<8)|(std::uint32_t(length[2])<<16)|(std::uint32_t(length[3])<<24);
    if(!n||n>cap)return false;
    data.resize(n);return transfer(pipe,stop,data.data(),n,false,timeout);
}
bool connect(HANDLE pipe,HANDLE stop){
    Handle event(CreateEventW(nullptr,TRUE,FALSE,nullptr));if(!event.valid())return false;
    OVERLAPPED ov{};ov.hEvent=event.value;DWORD bytes=0;
    if(ConnectNamedPipe(pipe,&ov))return true;
    const auto status=GetLastError();
    if(status==ERROR_PIPE_CONNECTED)return true;
    return status==ERROR_IO_PENDING&&finish(pipe,stop,ov,bytes,INFINITE);
}
}
struct LocalPipe::Impl {
    LiveBridge& bridge;Handle pipe,stopping;std::string name;std::thread worker;std::atomic_bool active{false};
    explicit Impl(LiveBridge& b):bridge(b){
        name=endpointId();if(name.empty())return;
        stopping.value=CreateEventW(nullptr,TRUE,FALSE,nullptr);
        UserSecurity sec;if(!stopping.valid()||!sec.init())return;
        SECURITY_ATTRIBUTES sa{sizeof(sa),sec.descriptor,FALSE};
        pipe.value=CreateNamedPipeW(wide(name).c_str(),PIPE_ACCESS_DUPLEX|FILE_FLAG_FIRST_PIPE_INSTANCE|FILE_FLAG_OVERLAPPED,
            PIPE_TYPE_BYTE|PIPE_READMODE_BYTE|PIPE_WAIT|PIPE_REJECT_REMOTE_CLIENTS,1,responseMax,requestMax,ioTimeout,&sa);
        if(!pipe.valid())return;
        active=true;
        worker=std::thread([this]{
            while(WaitForSingleObject(stopping.value,0)!=WAIT_OBJECT_0){
                if(!connect(pipe.value,stopping.value))break;
                std::string input,output;
                if(get(pipe.value,stopping.value,input,requestMax,ioTimeout)){
                    output=bridge.submit(input);
                    if(put(pipe.value,stopping.value,output,responseMax,ioTimeout)){
                        // ACK: wait until the client has received the complete response.
                        char acknowledged=0;transfer(pipe.value,stopping.value,&acknowledged,1,false,ioTimeout);
                    }
                }
                DisconnectNamedPipe(pipe.value);
            }
            active=false;
        });
    }
    void stop()noexcept{if(stopping.valid())SetEvent(stopping.value);bridge.stop();if(worker.joinable())worker.join();if(pipe.valid()){CloseHandle(pipe.value);pipe.value=INVALID_HANDLE_VALUE;}active=false;}
    ~Impl(){stop();}
};
LocalPipe::LocalPipe(LiveBridge& b):impl_(std::make_unique<Impl>(b)){}
LocalPipe::~LocalPipe()=default;
bool LocalPipe::started()const noexcept{return impl_&&impl_->pipe.valid()&&impl_->active.load();}
std::string LocalPipe::endpoint()const{return started()?impl_->name:"";}
void LocalPipe::stop()noexcept{if(impl_)impl_->stop();}
std::string localPipeRequest(const std::string& endpoint,const std::string& request){
    if(!validEndpoint(endpoint)||request.empty()||request.size()>requestMax)return error("Invalid local TriForge endpoint or request");
    auto name=wide(endpoint);
    if(!WaitNamedPipeW(name.c_str(),ioTimeout))return error("TriForge local editor pipe unavailable");
    Handle pipe(CreateFileW(name.c_str(),GENERIC_READ|GENERIC_WRITE,0,nullptr,OPEN_EXISTING,
                            FILE_FLAG_OVERLAPPED|SECURITY_SQOS_PRESENT|SECURITY_IDENTIFICATION,nullptr));
    if(!pipe.valid())return error("Could not open local TriForge editor");
    std::string input=request,output;
    if(!put(pipe.value,nullptr,input,requestMax,ioTimeout))return error("Editor request failed");
    // A user approval dialog may remain open. No artificial timeout can imply
    // that an already-approved edit failed. Closing editor closes its pipe.
    if(!get(pipe.value,nullptr,output,responseMax,INFINITE))return error("Editor disconnected; inspect actual document state");
    char ack=1;transfer(pipe.value,nullptr,&ack,1,true,ioTimeout);
    return output;
}
}
#endif
