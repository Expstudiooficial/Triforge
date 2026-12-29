#include "triforge/live_agent_bridge.hpp"
#include <algorithm>
#include <stdexcept>
namespace triforge::agent {
namespace {
constexpr std::size_t maxPending=16,maxInput=65536,maxOutput=1u<<20;
std::string wrap(bool ok,const std::string& msg){
    if(msg.size()>maxOutput/2)return "{\"ok\":false,\"text\":\"Response exceeds local bridge limit\"}";
    std::string s=std::string("{\"ok\":")+(ok?"true":"false")+",\"text\":"+jsonString(msg)+"}";
    if(s.size()>maxOutput)return "{\"ok\":false,\"text\":\"Response exceeds local bridge limit\"}";
    return s;
}
std::string list(const Tools& tools){
    std::string s="{\"tools\":[";bool first=true;
    for(const auto& d:tools.list()){
        if(!first)s+=",";
        first=false;
        s+="{\"name\":"+jsonString(d.name)+",\"description\":"+jsonString(d.description)+",\"inputSchema\":"+d.schema+
        ",\"annotations\":{\"readOnlyHint\":"+(d.risk==Risk::Read?"true":"false")+",\"destructiveHint\":"+(d.risk==Risk::Destructive?"true":"false")+",\"openWorldHint\":false}}";
    }
    return s+"]}";
}
}
LiveBridge::LiveBridge(editor::Document& doc,Mode mode,Tools::Approve approve,Tools::Audit audit,Gate gate,Changed changed)
 :tools_(doc,mode,std::move(approve),audit),rejectedAudit_(std::move(audit)),gate_(std::move(gate)),changed_(std::move(changed)),owner_(std::this_thread::get_id()){}
LiveBridge::~LiveBridge(){stop();}
void LiveBridge::requireOwner()const{if(std::this_thread::get_id()!=owner_)throw std::logic_error("LiveBridge owner-thread operation required");}
void LiveBridge::setMode(Mode m){requireOwner();tools_.setMode(m);}
std::string LiveBridge::submit(const std::string& input,std::chrono::milliseconds timeout){
    if(std::this_thread::get_id()==owner_)return wrap(false,"Submit must run on a worker thread");
    if(input.size()>maxInput)return wrap(false,"Request exceeds 64 KiB");
    if(timeout<=std::chrono::milliseconds::zero())return wrap(false,"Invalid queue timeout");
    auto r=std::make_shared<Request>();r->input=input;
    std::unique_lock lock(mutex_);
    if(stopping_)return wrap(false,"Live agent is stopped");
    if(waiting_.size()>=maxPending)return wrap(false,"Live agent queue full");
    waiting_.push_back(r);
    if(!r->changed.wait_for(lock,timeout,[&]{return r->started||r->done;})){
        const auto i=std::find(waiting_.begin(),waiting_.end(),r);
        if(i!=waiting_.end())waiting_.erase(i);
        return wrap(false,"Editor busy; request expired without execution");
    }
    r->changed.wait(lock,[&]{return r->done;});
    return r->output;
}
std::size_t LiveBridge::pump(std::size_t max){
    requireOwner();
    std::size_t count=0;
    while(count<max){
        std::shared_ptr<Request> r;
        {
            std::lock_guard lock(mutex_);
            if(stopping_||waiting_.empty())break;
            r=waiting_.front();waiting_.pop_front();r->started=true;r->changed.notify_all();
        }
        std::string output;
        try{output=run(r->input);}catch(...){output=wrap(false,"Live agent operation failed");}
        {
            std::lock_guard lock(mutex_);
            r->output=std::move(output);r->done=true;r->changed.notify_all();
        }
        ++count;
    }
    return count;
}
void LiveBridge::stop()noexcept{
    std::lock_guard lock(mutex_);
    stopping_=true;
    for(auto& r:waiting_){r->output="{\"ok\":false,\"text\":\"Live agent stopped before execution\"}";r->done=true;r->changed.notify_all();}
    waiting_.clear();
}
std::string LiveBridge::run(const std::string& input){
    auto p=engine::parseJson(input);
    if(!p.ok||!p.value.isObject()||!uniqueKeys(p.value))return wrap(false,"Invalid request");
    auto op=p.value.find("operation");
    if(!op||!op->isString())return wrap(false,"Missing operation");
    if(op->str=="list"&&p.value.object.size()==1)return wrap(true,list(tools_));
    auto name=p.value.find("name"),args=p.value.find("arguments");
    if(op->str!="call"||p.value.object.size()!=3||!name||!name->isString()||!args||!args->isObject())return wrap(false,"Invalid call request");
    const auto& descriptors=tools_.list();
    const auto i=std::find_if(descriptors.begin(),descriptors.end(),[&](auto& d){return d.name==name->str;});
    auto rejected=[this](const std::string& tool){if(rejectedAudit_)try{rejectedAudit_({tool,false,"rejected"});}catch(...){}};
    if(i==descriptors.end()){rejected("<unknown>");return wrap(false,"Unknown tool");}
    if(gate_){auto reason=gate_(*i);if(reason){rejected(i->name);return wrap(false,*reason);}}
    auto r=tools_.call(name->str,*args);
    if(r.ok&&i->risk!=Risk::Read&&changed_){
        // The operation has already completed; do not report failure due to
        // a presentation notification callback.
        try{changed_(*i);}catch(...){}
    }
    return wrap(r.ok,r.text);
}
}
