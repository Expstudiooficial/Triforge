#include "triforge/providers.hpp"
#include <iostream>
#include <stdexcept>
#include <string>
#include <vector>
#include <algorithm>
using namespace triforge::providers;
namespace {
int checks=0;
void check(bool value) {
    ++checks;
    if(!value) throw std::runtime_error("check failed: "+std::to_string(checks));
}
const std::string key="synthetic-key-for-tests";
Response response(std::string body,int status=200){return {status,std::move(body)};}
bool has(std::string_view s,std::string_view p){return s.find(p)!=std::string_view::npos;}
void openai() {
    Session s(Provider::OpenAI,key);
    int calls=0;
    Transport transport=[&](const Request& q,std::string_view k) {
        ++calls;check(k==key&&q.auth==Auth::Bearer&&!has(q.url,key)&&!has(q.body,key));
        if(calls==1) {
            check(q.url=="https://api.openai.com/v1/models?limit=100"&&q.body.empty());
            return response(R"({"data":[{"id":"gpt-6.3-astra"}],"has_more":true,"last_id":"cursor/?&"})");
        }
        if(calls==2) {
            check(has(q.url,"after=cursor%2F%3F%26"));
            return response(R"({"data":[{"id":"gpt-6.3-astra"},{"id":"new-model"}],"has_more":false})");
        }
        check(q.url=="https://api.openai.com/v1/responses");
        check(has(q.body,R"("effort":"max")")&&has(q.body,R"("max_output_tokens":400)")&&
              has(q.body,R"("store":false)")&&has(q.body,R"(\u000a)")&&has(q.body,R"(\")"));
        return response(R"({"status":"completed","output":[{"type":"reasoning","content":[{"type":"output_text","text":"ignored"}]},{"type":"message","content":[{"type":"output_text","text":"done"}]}]})");
    };
    auto cat=s.refresh(transport);
    check(cat.ok&&cat.models.size()==2&&cat.models[0].reasoningLevels==std::vector<std::string>{"low","medium","high","xhigh","max"});
    check(cat.models[1].reasoningLevels.empty());
    check(!s.sendText(transport,"new-model","test",12,"high").ok&&calls==2);
    check(!s.sendText(transport,"gpt-6.3-astra","test",12,"none").ok&&calls==2);
    check(!s.sendText(transport,"never-listed","test",12).ok&&calls==2);
    auto result=s.sendText(transport,"gpt-6.3-astra","Hello\n\"there\"",400,"max");
    check(result.ok&&result.text=="done"&&calls==3);
    s.clear();check(!s.configured()&&!s.refresh(transport).ok&&calls==3);
}
void gemini() {
    Session s(Provider::Gemini,key);int calls=0;
    auto t=[&](const Request& q,std::string_view k) {
        ++calls;check(k==key&&q.auth==Auth::GoogleKey&&!has(q.url,key));
        if(calls==1){check(has(q.url,"pageSize=100"));
            return response(R"({"models":[{"name":"models/gemini-4-neon","displayName":"Neon","supportedGenerationMethods":["generateContent"]},{"name":"models/gemini-4-carbon"}],"nextPageToken":"a/+"})");}
        if(calls==2){check(has(q.url,"pageToken=a%2F%2B"));
            return response(R"({"models":[{"name":"models/gemini-helium"},{"name":"models/future"}]})");}
        check(q.url=="https://generativelanguage.googleapis.com/v1beta/interactions"&&has(q.body,R"("model":"gemini-4-neon")")&&has(q.body,R"("thinking_level":"xhigh")")&&has(q.body,R"("max_output_tokens":200)"));
        return response(R"({"status":"completed","steps":[{"type":"thought"},{"type":"model_output","content":[{"type":"text","text":"ok"}]}]})");
    };
    auto c=s.refresh(t); check(c.ok&&c.models.size()==4&&c.models[0].displayName=="Neon"&&c.models[0].generationAdvertised);
    check(c.models[0].reasoningLevels.back()=="xhigh"&&c.models[1].reasoningLevels.back()=="high");
    check(c.models[2].reasoningLevels.front()=="minimal"&&c.models[3].reasoningLevels.empty());
    check(!s.sendText(t,c.models[1].id,"prompt",20,"xhigh").ok&&calls==2);
    check(s.sendText(t,c.models[0].id,"prompt",200,"xhigh").text=="ok");
}
void claude() {
    Session s(Provider::Claude,key);int calls=0;
    auto t=[&](const Request& q,std::string_view k) {
        ++calls;check(k==key&&q.auth==Auth::AnthropicKey);
        if(calls==1){check(q.url=="https://api.anthropic.com/v1/models?limit=100");
          return response(R"({"data":[{"id":"claude-new-unseen","capabilities":{"effort":{"supported":true,"low":{"supported":true},"medium":{"supported":false},"max":{"supported":true}}}}],"has_more":true,"last_id":"claude-new-unseen"})");}
        if(calls==2){check(has(q.url,"after_id=claude-new-unseen"));
          return response(R"({"data":[{"id":"claude-unsupported","capabilities":{"effort":{"supported":false,"max":{"supported":true}}}},{"id":"claude-no-metadata"}],"has_more":false})");}
        check(q.url=="https://api.anthropic.com/v1/messages"&&has(q.body,R"("output_config":{"effort":"max"})")&&has(q.body,R"("max_tokens":400)"));
        return response(R"({"stop_reason":"end_turn","content":[{"type":"thinking","thinking":"ignored"},{"type":"text","text":"yes"}]})");
    };
    auto c=s.refresh(t);
    check(c.ok&&c.models.size()==3&&c.models[0].reasoningLevels==std::vector<std::string>{"low","max"});
    check(c.models[1].reasoningLevels.empty()&&c.models[2].reasoningLevels.empty());
    check(!s.sendText(t,c.models[0].id,"prompt",400,"medium").ok&&calls==2);
    check(s.sendText(t,c.models[0].id,"prompt",400,"max").text=="yes");
}
void groq() {
    Session s(Provider::Groq,key);int calls=0;
    auto t=[&](const Request& q,std::string_view) {
        ++calls;check(q.auth==Auth::Bearer);
        if(calls==1){check(q.url=="https://api.groq.com/openai/v1/models");
         return response(R"({"data":[{"id":"openai/gpt-oss-20b"},{"id":"qwen/qwen3.8-27b"},{"id":"meta-models/muse-spark-open"},{"id":"some-other"}]})");}
        check(q.url=="https://api.groq.com/openai/v1/chat/completions"&&has(q.body,R"("reasoning_effort":"xhigh")")&&has(q.body,R"("reasoning_format":"hidden")"));
        return response(R"({"choices":[{"finish_reason":"stop","message":{"content":"yes","reasoning":"ignored"}}]})");
    };
    auto c=s.refresh(t);check(c.ok&&c.models.size()==4);
    check(c.models[0].reasoningLevels.size()==3&&c.models[1].reasoningLevels.front()=="none"&&c.models[2].reasoningLevels.back()=="xhigh"&&c.models[3].reasoningLevels.empty());
    check(!s.sendText(t,c.models[0].id,"prompt",400,"xhigh").ok&&calls==1);
    check(s.sendText(t,c.models[2].id,"prompt",400,"xhigh").text=="yes");
}
void custom() {
    for(const auto* url:{"http://example.com/v1","https://user@example.com/v1","https://example.com/v1?secret=yes","https://example.com/a/../b","https://example.com:443/v1","https://example.com/%2e","https://example.com/#fragment"}) {
        bool bad=false;try{Session s(Provider::Compatible,key,url,true);}catch(const std::invalid_argument&){bad=true;}
        check(bad);
    }
    bool bad=false;try{Session s(Provider::Compatible,key,"https://my.vendor.example/v1",false);}catch(const std::invalid_argument&){bad=true;}check(bad);
    bad=false;try{Session s(Provider::OpenAI,key,"https://my.vendor.example/v1",true);}catch(const std::invalid_argument&){bad=true;}check(bad);
    bad=false;try{Session s(Provider::OpenAI,"bad\r\nheader");}catch(const std::invalid_argument&){bad=true;}check(bad);
    Session s(Provider::Compatible,key,"https://my.vendor.example/v1/",true);
    int calls=0;
    auto t=[&](const Request& q,std::string_view k) {
        ++calls;check(k==key&&q.auth==Auth::Bearer);
        if(calls==1){check(q.url=="https://my.vendor.example/v1/models");return response(R"({"data":[{"id":"gpt-6.3-astra","reasoning":["high"]}]})");}
        check(q.url=="https://my.vendor.example/v1/chat/completions"&&!has(q.body,"reasoning_effort")&&has(q.body,R"("max_tokens":40)"));
        return response(R"({"choices":[{"finish_reason":"stop","message":{"content":"custom"}}]})");
    };
    auto c=s.refresh(t);check(c.ok&&c.models[0].reasoningLevels.empty());
    check(!s.sendText(t,c.models[0].id,"test",40,"high").ok&&calls==1);
    check(s.sendText(t,c.models[0].id,"test",40).text=="custom");
}
void adverse() {
    Session s(Provider::OpenAI,key);
    auto api=[&](const Request&,std::string_view){return response(R"({"data":[{"id":"known"}]})");};
    check(s.refresh(api).ok);
    int leakedCalls=0;auto rejectLeak=[&](const Request&,std::string_view){++leakedCalls;return response("{}");};
    check(!s.sendText(rejectLeak,"known","please include "+key,12).ok&&leakedCalls==0);
    for(const auto& body:{std::string("{}"),std::string("not json"),std::string(R"({"data":[{"id":"a","id":"b"}]})"),std::string(R"({"data":[{"id":""}]})"),std::string(4*1024*1024+1,'a')}) {
        auto bad=[&](const Request&,std::string_view){return response(body);};
        check(!s.refresh(bad).ok);
        check(!s.sendText(api,"known","prompt",12).ok);
    }
    auto loop=[](const Request&,std::string_view){return response(R"({"data":[{"id":"loop"}],"has_more":true,"last_id":"repeat"})");};
    check(!s.refresh(loop).ok);
    auto authFailure=[&](const Request&,std::string_view){return response(key,401);};
    auto auth=s.refresh(authFailure);check(!auth.ok&&!has(auth.error,key));
    auto redirect=[](const Request&,std::string_view){return response("redirect",302);};
    check(!s.refresh(redirect).ok);
    auto throwing=[](const Request&,std::string_view)->Response{throw std::runtime_error("test");};
    check(!s.refresh(throwing).ok);
    auto echo=[&](const Request&,std::string_view){return response("{\"data\":[{\"id\":\""+key+"\"}]}");};
    check(!s.refresh(echo).ok);
    const std::string quotedKey="synthetic\"secret";
    Session quoted(Provider::OpenAI,quotedKey);
    check(quoted.refresh(api).ok);
    check(!quoted.sendText(rejectLeak,"known","please include "+quotedKey,12).ok&&leakedCalls==0);
    auto escapedEcho=[](const Request&,std::string_view){return response(R"({"status":"completed","output":[{"type":"message","content":[{"type":"output_text","text":"synthetic\"secret"}]}]})");};
    check(!quoted.sendText(escapedEcho,"known","hello",12).ok);
    auto escapedCatalog=[](const Request&,std::string_view){return response(R"({"data":[{"id":"known","display_name":"synthetic\"secret"}]})");};
    check(!quoted.refresh(escapedCatalog).ok);
}
}
int main() {
    try {openai();gemini();claude();groq();custom();adverse();
#ifdef TRIFORGE_PROVIDER_HAS_CURL
        check(curlTransport(Request{"http://example.invalid",Auth::Bearer,{},Dialect::Responses},key).status==0);
        check(curlTransport(Request{"https://example.invalid",Auth::Bearer,{},Dialect::Responses},"bad\nheader").status==0);
#endif
    }
    catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}
    std::cout<<"Provider contract: "<<checks<<" checks passed (mock transport; no live usage)\n";
}
