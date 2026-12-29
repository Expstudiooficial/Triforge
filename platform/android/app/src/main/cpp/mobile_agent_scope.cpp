#include "mobile_agent_scope.hpp"
#include <algorithm>
#include <charconv>
#include <cmath>
#include <stdexcept>
#include <string_view>
#include <utility>
namespace triforge::mobile {
namespace {
using agent::Json;
constexpr std::size_t MobileEntityLimit=1024;
bool containsSecret(std::string_view data){
    std::string lower;lower.reserve(data.size());
    for(unsigned char c:data)lower.push_back(c>='A'&&c<='Z'?static_cast<char>(c-'A'+'a'):static_cast<char>(c));
    for(auto marker:{"sk-","ghp_","github_pat_","aiza","xoxb-","xoxp-","bearer ","authorization:","api_key","api key:","password=","password:","-----begin","private_key","@","/sdcard/","/storage/emulated/"})
        if(lower.find(marker)!=lower.npos)return true;
    return false;
}
std::optional<editor::EntityId> decimalId(const Json& value){
    if(!value.isString()||value.str.empty()||value.str.size()>20||value.str[0]<'1'||value.str[0]>'9')return {};
    editor::EntityId id{};
    auto p=std::from_chars(value.str.data(),value.str.data()+value.str.size(),id);
    if(p.ec!=std::errc{}||p.ptr!=value.str.data()+value.str.size()||!id)return {};
    return id;
}
bool numericValue(const Json& value){
    if(value.isNumber())return std::isfinite(value.number);
    return value.isArray()&&value.array.size()==3&&std::all_of(value.array.begin(),value.array.end(),[](const Json& j){return j.isNumber()&&std::isfinite(j.number);});
}
bool simpleName(const Json& value){
    if(!value.isString()||value.str.empty()||value.str.size()>48)return false;
    return std::all_of(value.str.begin(),value.str.end(),[](unsigned char c){return (c>='a'&&c<='z')||(c>='A'&&c<='Z')||(c>='0'&&c<='9')||c==' '||c=='-'||c=='_';});
}
bool safeResult(const Json& j){
    if(j.isBool()||j.type==Json::Type::Null||numericValue(j))return true;
    if(j.isString())return decimalId(j).has_value();
    if(!j.isObject())return false;
    for(const auto& [key,value]:j.object){
        if(key=="id"){if(!decimalId(value))return false;}
        else if(key=="entities"){if(!value.isNumber()||value.number<0||value.number>MobileEntityLimit)return false;}
        else if(key=="canUndo"||key=="canRedo"||key=="ok"){if(!value.isBool())return false;}
        else return false;
    }
    return true;
}
}
MobileAgentScope::MobileAgentScope(editor::Document& doc,bool enabled,agent::Mode mode,unsigned groups,bool includeSelection,
    std::string model,std::string effort,std::string goal,agent::Tools::Approve approve,Cancelled cancelled,Persist persist):
    doc_(doc),cancelled_(std::move(cancelled)),persist_(std::move(persist)){
    if(groups==0||(groups&~31u)!=0||!cancelled_||!persist_)throw std::invalid_argument("Invalid mobile agent scope");
    if(mode!=agent::Mode::Ask&&mode!=agent::Mode::Auto&&mode!=agent::Mode::FullPower)throw std::invalid_argument("Invalid permission mode");
    if(includeSelection&&doc_.selection())allowedIds_.insert(*doc_.selection());
    tools_=std::make_unique<agent::Tools>(doc_,mode,[this,approve=std::move(approve)](const auto& descriptor,const auto& args){
        return !stopped()&&approve&&approve(descriptor,args)&&!stopped();
    },[this](const agent::AuditEntry& entry){
        // No names, arguments, data, prompt or credentials in the audit.
        if(audit_.size()<2048)audit_+=entry.tool+": "+entry.outcome+"\n";
    });
    auto add=[&](std::string name){
        if(std::none_of(tools_->list().begin(),tools_->list().end(),[&](const auto& d){return d.name==name;}))throw std::logic_error("Unknown tool in mobile scope");
        admitted_.push_back(std::move(name));
    };
    if(groups&SceneSummary)add("scene_summary");
    if(includeSelection&&!allowedIds_.empty())add("selection_get");
    if(groups&CreatePrimitives)for(auto name:{"entity_create","entity_create_cube","entity_create_plane","entity_create_sphere","entity_create_camera","entity_create_directional_light","entity_create_point_light"})add(name);
    if(groups&Transforms)for(auto name:{"transform_get_position","transform_get_rotation_degrees","transform_get_scale","transform_set_position","transform_set_rotation_degrees","transform_set_scale","transform_translate","transform_reset"})add(name);
    if(groups&Materials)for(auto base:{"material_albedo","material_roughness","material_metallic","material_emissive","material_emissive_intensity"}){
        add(std::string(base)+"_get");add(std::string(base)+"_set");
    }
    // A selected pre-existing subtree may contain unrelated children. Deletion
    // is never exposed in that scope. Newly created trees contain only new IDs.
    if((groups&DeleteNew)&&!includeSelection&&mode!=agent::Mode::Auto)add("entity_delete_subtree");
    agent::RunOptions options;
    options.userEnabled=enabled&&!admitted_.empty();
    options.model=std::move(model);options.effort=std::move(effort);options.allowedTools=admitted_;
    options.maxModelTurns=8;options.maxToolCalls=6;options.outputTokensPerTurn=1024;
    options.maxPromptBytes=48*1024;options.maxToolResultBytes=2048;
    run_=std::make_unique<agent::AgentRun>(*tools_,std::move(options),std::move(goal),[this](auto d,auto v){return disclosure(d,v);});
}
bool MobileAgentScope::stopped() const{
    try{return !cancelled_||cancelled_();}
    catch(...){return true;}
}
bool MobileAgentScope::disclosure(agent::Disclosure kind,std::string_view data) const{
    if(stopped()||containsSecret(data))return false;
    if(kind==agent::Disclosure::Goal||kind==agent::Disclosure::OutboundPrompt||kind==agent::Disclosure::ModelAnswer)return true;
    auto parsed=engine::parseJson(std::string(data));
    if(!parsed.ok||!agent::uniqueKeys(parsed.value))return false;
    if(kind==agent::Disclosure::ToolResult)return safeResult(parsed.value);
    if(kind!=agent::Disclosure::ToolArguments||!parsed.value.isObject())return false;
    // The allowlist has no arbitrary names, file paths, scripts, commands or
    // bulk scene reads. Every identifier is checked before tool dispatch.
    for(const auto& [field,value]:parsed.value.object){
        if(field=="id"||field=="parent"){
            if(field=="parent"&&value.type==Json::Type::Null)continue;
            auto id=decimalId(value);if(!id||!allowedIds_.count(*id)||!doc_.find(*id))return false;
        }else if(field=="name"){
            if(!simpleName(value)||doc_.entities().size()>=MobileEntityLimit)return false;
        }else if(field=="value"||field=="delta"){
            if(!numericValue(value))return false;
        }else return false;
    }
    return true;
}
std::optional<agent::ModelRequest> MobileAgentScope::next(){
    if(stopped())run_->cancel();
    return run_->nextModelRequest();
}
bool MobileAgentScope::accept(std::uint64_t ticket,const providers::TextResult& response){
    if(stopped()){run_->cancel();return false;}
    auto before=run_->successfulEdits();
    std::set<editor::EntityId> existing;
    for(const auto& entity:doc_.entities())existing.insert(entity.id);
    bool accepted=run_->acceptModelReply(ticket,response);
    if(accepted&&run_->successfulEdits()>before){
        for(const auto& entity:doc_.entities())if(!existing.count(entity.id))allowedIds_.insert(entity.id);
        for(auto it=allowedIds_.begin();it!=allowedIds_.end();)if(!doc_.find(*it))it=allowedIds_.erase(it);else ++it;
        bool saved=false;try{saved=persist_();}catch(...){}
        if(!saved){status_="Edit applied but autosave failed; export your project. Run stopped.";run_->cancel();}
    }
    if(stopped())run_->cancel();
    return accepted;
}
void MobileAgentScope::cancel(){run_->cancel();}
agent::RunState MobileAgentScope::state() const{return run_->state();}
std::string MobileAgentScope::message() const{return !status_.empty()?status_:run_->message();}
unsigned MobileAgentScope::turns() const{return run_->modelTurns();}
unsigned MobileAgentScope::tools() const{return run_->successfulTools();}
unsigned MobileAgentScope::edits() const{return run_->successfulEdits();}
}
