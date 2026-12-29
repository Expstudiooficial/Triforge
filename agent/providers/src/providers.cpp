#include "triforge/providers.hpp"
#include "engine/Json.h"
#include <algorithm>
#include <set>
#include <stdexcept>
#include <utility>
namespace triforge::providers {
namespace {
using engine::Json;
constexpr std::size_t MaxBody = 4*1024*1024, MaxModels = 10000, MaxPages = 24;
void wipe(char* p, std::size_t n) noexcept {
    volatile char* v = p;
    for(std::size_t i=0;i<n;++i) v[i]=0;
}
const Json* child(const Json* obj, const char* k) {
    return obj ? obj->find(k) : nullptr;
}
std::string value(const Json* obj, const char* k) {
    const auto* v=child(obj,k);
    return v && v->isString()?v->str:std::string{};
}
bool truth(const Json* obj,const char* k) {
    const auto* v=child(obj,k);
    return v && v->isBool() && v->boolean;
}
bool support(const Json* obj,const char* k) { return truth(child(obj,k),"supported"); }
bool validText(std::string_view s,std::size_t cap) {
    return !s.empty() && s.size()<=cap &&
        std::all_of(s.begin(),s.end(),[](unsigned char c){return c>=0x20 && c!=0x7f;});
}
bool cleanKey(std::string_view s) {
    return validText(s,8192) &&
        std::all_of(s.begin(),s.end(),[](unsigned char c){return c<0x7f && c!=' ';});
}
bool safeUrlChar(unsigned char c) {
    return (c>='a'&&c<='z')||(c>='A'&&c<='Z')||(c>='0'&&c<='9')||c=='-'||c=='_'||c=='.';
}
bool validBase(std::string_view url) {
    if(url.size()>1024 || !url.starts_with("https://")) return false;
    auto rest=url.substr(8); auto slash=rest.find('/');
    const auto host=rest.substr(0,slash);
    if(host.empty() || host.find('.')==std::string_view::npos ||
       !std::all_of(host.begin(),host.end(),safeUrlChar) ||
       host.front()=='.' || host.back()=='.' || host.find("..")!=std::string_view::npos)
        return false;
    // DNS names only; no ports, percent escapes, user info, query or fragment.
    if(!std::any_of(host.begin(),host.end(),[](char c){return (c>='A'&&c<='Z')||(c>='a'&&c<='z');})) return false;
    if(slash!=std::string_view::npos) {
        const auto p=rest.substr(slash);
        if(!std::all_of(p.begin(),p.end(),[](unsigned char c){return c=='/'||safeUrlChar(c);}) ||
           p.find("..")!=std::string_view::npos || p.find("//")!=std::string_view::npos)
            return false;
    }
    return true;
}
std::string encode(std::string_view s) {
    constexpr char hex[]="0123456789ABCDEF";
    std::string result;
    for(unsigned char c:s) {
        if(safeUrlChar(c)||c=='~') result.push_back(static_cast<char>(c));
        else { result.push_back('%'); result.push_back(hex[c>>4]); result.push_back(hex[c&15]); }
    }
    return result;
}
std::string quote(std::string_view s) {
    std::string out="\"";
    constexpr char hex[]="0123456789abcdef";
    for(unsigned char c:s) {
        if(c=='\\' || c=='"') { out.push_back('\\'); out.push_back(static_cast<char>(c)); }
        else if(c<32) { out+="\\u00"; out.push_back(hex[c>>4]);out.push_back(hex[c&15]); }
        else out.push_back(static_cast<char>(c));
    }
    return out+'"';
}
Auth auth(Provider p) {
    if(p==Provider::Gemini) return Auth::GoogleKey;
    if(p==Provider::Claude) return Auth::AnthropicKey;
    return Auth::Bearer;
}
Dialect dialect(Provider p) {
    if(p==Provider::Gemini) return Dialect::Interactions;
    if(p==Provider::Claude) return Dialect::Messages;
    if(p==Provider::OpenAI) return Dialect::Responses;
    return Dialect::ChatCompletions;
}
void setLevels(Model& m,std::initializer_list<const char*> levels,const char* evidence) {
    for(auto level:levels) m.reasoningLevels.emplace_back(level);
    m.evidence=evidence;
}
void reasoning(Provider p, Model& m, const Json& model) {
    const auto& id=m.id;
    if(p==Provider::Claude) {
        const auto* effort=child(child(&model,"capabilities"),"effort");
        if(truth(effort,"supported")) {
            for(const auto* name:{"low","medium","high","xhigh","max"})
                if(support(effort,name)) m.reasoningLevels.emplace_back(name);
        }
        if(!m.reasoningLevels.empty()) m.evidence="Claude Models API: capabilities.effort";
    } else if(p==Provider::OpenAI) {
        // Exact IDs only; don't infer effort from names or a model-family alias.
        if(id=="gpt-6.3-astra") setLevels(m,{"low","medium","high","xhigh","max"},
            "OpenAI GPT-6.3 Astra Responses API documentation");
        else if(id=="gpt-5.5") setLevels(m,{"none","low","medium","high","xhigh"},
            "OpenAI GPT-5.5 Responses API documentation");
    } else if(p==Provider::Groq) {
        constexpr const char* e="Groq reasoning model documentation";
        if(id=="openai/gpt-oss-20b" || id=="openai/gpt-oss-120b") setLevels(m,{"low","medium","high"},e);
        else if(id=="qwen/qwen3.8-27b") setLevels(m,{"none","default","low","medium","high"},e);
        else if(id=="meta-models/muse-spark-open") setLevels(m,{"low","medium","high","xhigh"},e);
    } else if(p==Provider::Gemini) {
        constexpr const char* e="Gemini Interactions API thinking levels documentation";
        if(id=="models/gemini-4-neon" || id=="models/gemini-4-hydrogen") setLevels(m,{"low","medium","high","xhigh"},e);
        else if(id=="models/gemini-helium") setLevels(m,{"minimal","low","medium","high","xhigh"},e);
        else if(id=="models/gemini-4-carbon" || id=="models/gemini-3.8-flash" || id=="models/gemini-3.1-pro-preview" || id=="models/gemini-2.5-flash-lite") setLevels(m,{"low","medium","high"},e);
        else if(id=="models/gemini-3.6-flash" || id=="models/gemini-3.5-flash-lite" || id=="models/gemini-3.1-flash-lite" || id=="models/gemini-3-flash-preview" || id=="models/gemini-robotics-er-2-preview") setLevels(m,{"minimal","low","medium","high"},e);
        else if(id=="models/gemini-3-pro-preview") setLevels(m,{"low","high"},e);
        else if(id=="models/gemini-nano-banana-3" || id=="models/gemini-nano-banana-2.1") setLevels(m,{"minimal","medium","high"},e);
        else if(id=="models/gemini-3.1-flash-lite-image") setLevels(m,{"minimal","high"},e);
    }
}
std::string httpError(int status) {
    if(status==0) return "Provider connection failed";
    if(status==401||status==403) return "Provider authentication or authorization failed";
    if(status==429) return "Provider rate limit reached";
    return "Provider HTTP status "+std::to_string(status);
}
bool validResponse(const Response& r) {
    return r.status>=200 && r.status<300 && r.body.size()<=MaxBody;
}
std::string responseError(const Response& r) {
    return r.body.size()>MaxBody ? "Provider response exceeded size limit" : httpError(r.status);
}
bool uniqueKeys(const Json& j) {
    if(j.isObject()) {
        std::set<std::string> keys;
        for(const auto& [k,v]:j.object) if(!keys.insert(k).second||!uniqueKeys(v)) return false;
    } else if(j.isArray()) for(const auto& v:j.array) if(!uniqueKeys(v)) return false;
    return true;
}
bool appendText(std::string& out,const Json* j) {
    if(!j || !j->isString()) return false;
    if(out.size()+j->str.size()>MaxBody) return false;
    out+=j->str; return true;
}
bool appendTyped(std::string& out,const Json* arr,const char* expected) {
    if(!arr || !arr->isArray()) return false;
    for(const auto& item:arr->array) if(value(&item,"type")==expected)
        if(!appendText(out,child(&item,"text"))) return false;
    return true;
}
}
Session::Session(Provider p,std::string_view key,std::string customBase,bool approved):provider_(p) {
    if(!cleanKey(key)) throw std::invalid_argument("Invalid API key format");
    switch(p) {
        case Provider::OpenAI: base_="https://api.openai.com/v1";break;
        case Provider::Gemini: base_="https://generativelanguage.googleapis.com/v1beta";break;
        case Provider::Claude: base_="https://api.anthropic.com/v1";break;
        case Provider::Groq: base_="https://api.groq.com/openai/v1";break;
        case Provider::Compatible:
            if(!approved || !validBase(customBase)) throw std::invalid_argument("Custom HTTPS destination requires owner approval");
            if(customBase.back()=='/') customBase.pop_back();
            base_=std::move(customBase);break;
        default: throw std::invalid_argument("Unknown provider");
    }
    if(p!=Provider::Compatible && !customBase.empty()) throw std::invalid_argument("Fixed provider endpoint cannot be overridden");
    key_.assign(key.begin(),key.end());
}
Session::~Session(){clear();}
void Session::clear() noexcept {
    if(!key_.empty()) wipe(key_.data(),key_.size());
    key_.clear();
    catalog_.clear();
}
Response Session::perform(const Transport& transport,const Request& req) const {
    // All endpoints are built internally using a fixed base and encoded cursors.
    if(!configured() || !transport || !req.url.starts_with(base_+"/")) return {};
    try {
        auto secret=std::string_view(key_.data(),key_.size());
        if(req.url.find(secret)!=std::string::npos||req.body.find(secret)!=std::string::npos)return {};
        auto response=transport(req,secret);
        if(response.body.find(secret)!=std::string::npos) {
            wipe(response.body.data(),response.body.size());
            response.body.clear();return {};
        }
        return response;
    }
    catch(...) {return {};}
}
Request Session::listRequest(std::string_view cursor) const {
    Request req{base_+"/models",auth(provider_),{},dialect(provider_)};
    if(provider_==Provider::Gemini) {
        req.url+="?pageSize=100";
        if(!cursor.empty()) req.url+="&pageToken="+encode(cursor);
    } else if(provider_==Provider::Claude || provider_==Provider::OpenAI) {
        req.url+="?limit=100";
        if(!cursor.empty()) req.url+=(provider_==Provider::Claude?"&after_id=":"&after=")+encode(cursor);
    } else if(!cursor.empty()) {
        req.url+="?after="+encode(cursor);
    }
    return req;
}
Catalog Session::refresh(const Transport& transport) {
    catalog_.clear();
    if(!configured()) return {false,"Provider key is not configured",{}};
    Catalog out;
    std::set<std::string> cursors, models;
    std::string cursor;
    for(std::size_t page=0;page<MaxPages;++page) {
        auto r=perform(transport,listRequest(cursor));
        if(!validResponse(r)) return {false,responseError(r),{}};
        auto parsed=engine::parseJson(r.body);
        if(!parsed.ok || !parsed.value.isObject() || !uniqueKeys(parsed.value)) return {false,"Invalid provider catalog JSON",{}};
        const auto& root=parsed.value;
        const std::string_view secret(key_.data(),key_.size());
        const auto* arr=root.find(provider_==Provider::Gemini?"models":"data");
        if(!arr || !arr->isArray()) return {false,"Invalid provider catalog schema",{}};
        for(const auto& item:arr->array) {
            Model m;
            m.id=value(&item,provider_==Provider::Gemini?"name":"id");
            if(!validText(m.id,512)) return {false,"Invalid provider model identifier",{}};
            if(provider_==Provider::Gemini && !m.id.starts_with("models/")) return {false,"Invalid Gemini model identifier",{}};
            if(!models.insert(m.id).second) continue;
            if(models.size()>MaxModels) return {false,"Provider catalog exceeded model limit",{}};
            m.displayName=value(&item,provider_==Provider::Gemini?"displayName":"display_name");
            if(!validText(m.displayName,512)) m.displayName=m.id;
            if(m.id.find(secret)!=std::string::npos||m.displayName.find(secret)!=std::string::npos)return {false,"Provider catalog contained credential material",{}};
            if(provider_==Provider::Gemini) {
                if(const auto* methods=item.find("supportedGenerationMethods");methods&&methods->isArray())
                    for(const auto& method:methods->array)
                        if(method.isString()&&method.str=="generateContent") m.generationAdvertised=true;
            }
            reasoning(provider_,m,item);
            out.models.push_back(std::move(m));
        }
        if(provider_==Provider::Gemini) cursor=value(&root,"nextPageToken");
        else if(truth(&root,"has_more")) {
            cursor=value(&root,"last_id");
            if(cursor.empty()) return {false,"Missing pagination cursor",{}};
        } else cursor.clear();
        if(cursor.empty()) {
            catalog_=out.models;out.ok=true;return out;
        }
        if(cursor.find(secret)!=std::string::npos||!validText(cursor,4096)||!cursors.insert(cursor).second)
            return {false,"Invalid or repeated pagination cursor",{}};
    }
    return {false,"Provider catalog exceeded pagination limit",{}};
}
Request Session::inferenceRequest(const Model& model,std::string_view prompt,unsigned tokens,
                                  std::string_view effort) const {
    Request r{base_,auth(provider_),{},dialect(provider_)};
    const auto qid=quote(model.id), qprompt=quote(prompt), qe=quote(effort), n=std::to_string(tokens);
    switch(provider_) {
        case Provider::OpenAI:
            r.url+="/responses";
            r.body="{\"model\":"+qid+",\"input\":"+qprompt+",\"max_output_tokens\":"+n+",\"store\":false";
            if(!effort.empty()) r.body+=",\"reasoning\":{\"effort\":"+qe+"}";
            break;
        case Provider::Gemini:
            r.url+="/interactions";
            r.body="{\"model\":"+quote(std::string_view(model.id).substr(7))+
                ",\"input\":"+qprompt+",\"store\":false,\"generation_config\":{\"max_output_tokens\":"+n;
            if(!effort.empty()) r.body+=",\"thinking_level\":"+qe;
            r.body+="}";break;
        case Provider::Claude:
            r.url+="/messages";
            r.body="{\"model\":"+qid+",\"max_tokens\":"+n+",\"messages\":[{\"role\":\"user\",\"content\":"+qprompt+"}]";
            if(!effort.empty()) r.body+=",\"output_config\":{\"effort\":"+qe+"}";
            break;
        case Provider::Groq:
        case Provider::Compatible:
            r.url+="/chat/completions";
            r.body="{\"model\":"+qid+",\"messages\":[{\"role\":\"user\",\"content\":"+qprompt+
                "}],\""+(provider_==Provider::Compatible?"max_tokens":"max_completion_tokens")+"\":"+n+",\"stream\":false";
            if(!effort.empty()) r.body+=",\"reasoning_effort\":"+qe;
            if(provider_==Provider::Groq && !model.reasoningLevels.empty() &&
               model.id!="openai/gpt-oss-20b" && model.id!="openai/gpt-oss-120b")
                r.body+=",\"reasoning_format\":\"hidden\"";
            break;
    }
    r.body+="}";return r;
}
TextResult Session::sendText(const Transport& transport,std::string_view id,std::string_view prompt,
                             unsigned tokens,std::string_view effort) {
    if(!configured()) return {false,{},"Provider key is not configured"};
    const auto it=std::find_if(catalog_.begin(),catalog_.end(),[&](const Model& m){return m.id==id;});
    if(it==catalog_.end()) return {false,{},"Select a model from a successful refresh"};
    const std::string_view secret(key_.data(),key_.size());
    if(prompt.find(secret)!=std::string_view::npos)return {false,{},"Prompt contains the session credential; not sent"};
    if(prompt.empty() || prompt.size()>128*1024 || tokens==0 || tokens>128000)
        return {false,{},"Invalid prompt or output limit"};
    if(!effort.empty() && std::find(it->reasoningLevels.begin(),it->reasoningLevels.end(),effort)==it->reasoningLevels.end())
        return {false,{},"This model has no verified support for the selected reasoning effort"};
    auto r=perform(transport,inferenceRequest(*it,prompt,tokens,effort));
    if(!validResponse(r)) return {false,{},responseError(r)};
    auto parsed=engine::parseJson(r.body);
    if(!parsed.ok || !parsed.value.isObject() || !uniqueKeys(parsed.value)) return {false,{},"Invalid provider response"};
    const auto& root=parsed.value;
    std::string out;
    bool ok=false;
    switch(provider_) {
        case Provider::OpenAI: {
            const auto* items=root.find("output");
            ok=items&&items->isArray()&&value(&root,"status")=="completed";
            if(ok) for(const auto& item:items->array) {
                if(value(&item,"type")=="message")
                    ok=appendTyped(out,item.find("content"),"output_text")&&ok;
            }
            break;
        }
        case Provider::Gemini: {
            const auto* steps=root.find("steps");
            ok=steps&&steps->isArray()&&value(&root,"status")=="completed";
            if(ok) for(const auto& step:steps->array)
                if(value(&step,"type")=="model_output") ok=appendTyped(out,step.find("content"),"text")&&ok;
            break;
        }
        case Provider::Claude:
            ok=value(&root,"stop_reason")=="end_turn"&&appendTyped(out,root.find("content"),"text");break;
        case Provider::Groq:
        case Provider::Compatible: {
            const auto* choices=root.find("choices");
            ok=choices&&choices->isArray()&&!choices->array.empty();
            if(ok) {
                const auto& first=choices->array.front();
                ok=value(&first,"finish_reason")=="stop"&&appendText(out,child(first.find("message"),"content"));
            }
            break;
        }
    }
    if(!ok||out.empty()) return {false,{},"Provider did not return a complete text response"};
    if(out.find(secret)!=std::string::npos){wipe(out.data(),out.size());return {false,{},"Provider response contained credential material"};}
    return {true,std::move(out),{}};
}
} // namespace triforge::providers
