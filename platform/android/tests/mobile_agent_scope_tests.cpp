#include "mobile_agent_scope.hpp"
#include <cassert>
#include <iostream>
using namespace triforge;
using namespace triforge::mobile;
using namespace triforge::agent;
static bool reply(MobileAgentScope& scope,std::string text){
    auto r=scope.next();assert(r);
    return scope.accept(r->ticket,{true,std::move(text),{}});
}
int main(){
    editor::Document doc;auto original=doc.create("Original confidential geometry");assert(original);
    doc.select(*original);
    unsigned approvals=0,saves=0;
    bool cancelled=false;
    const auto approve=[&](const Descriptor&,const Json&){++approvals;return true;};
    const auto isCancelled=[&](){return cancelled;};
    const auto persist=[&](){++saves;return true;};
    {
        MobileAgentScope scope(doc,true,Mode::Ask,SceneSummary|CreatePrimitives|Transforms|Materials,false,"model","","Build one cube",approve,isCancelled,persist);
        assert(scope.admittedTools()==26);
        auto first=scope.next();assert(first);
        assert(first->prompt.find("Original confidential geometry")==std::string::npos);
        assert(scope.accept(first->ticket,{true,R"({"kind":"call","tool":"scene_summary","arguments":{}})",{}}));
        assert(approvals==0&&saves==0);
        assert(reply(scope,R"({"kind":"call","tool":"entity_create_cube","arguments":{"name":"New cube","parent":null}})"));
        assert(scope.edits()==1&&approvals==1&&saves==1&&doc.entities().size()==2);
        auto newId=doc.entities().back().id;
        assert(reply(scope,"{\"kind\":\"call\",\"tool\":\"transform_set_position\",\"arguments\":{\"id\":\""+std::to_string(newId)+"\",\"value\":[2,1,0]}}"));
        assert(scope.edits()==2&&approvals==2&&saves==2&&doc.find(newId)->transform.position[0]==2);
        assert(reply(scope,R"({"kind":"final","text":"Done"})"));
        assert(scope.state()==RunState::Finished&&scope.audit().find("New cube")==std::string::npos);
        assert(doc.undo()&&doc.find(newId)->transform.position[0]==0);
        assert(doc.redo()&&doc.find(newId)->transform.position[0]==2);
    }
    {
        MobileAgentScope scope(doc,true,Mode::Auto,Transforms,false,"model","","Move cube",approve,isCancelled,persist);
        assert(reply(scope,"{\"kind\":\"call\",\"tool\":\"transform_set_position\",\"arguments\":{\"id\":\""+std::to_string(*original)+"\",\"value\":[8,1,0]}}"));
        assert(scope.state()==RunState::Blocked&&doc.find(*original)->transform.position[0]==0&&approvals==2);
    }
    {
        doc.select(*original);
        MobileAgentScope scope(doc,true,Mode::Auto,Transforms|DeleteNew,true,"m","","Move selected",approve,isCancelled,persist);
        assert(reply(scope,R"({"kind":"call","tool":"selection_get","arguments":{}})"));
        assert(reply(scope,"{\"kind\":\"call\",\"tool\":\"transform_set_position\",\"arguments\":{\"id\":\""+std::to_string(*original)+"\",\"value\":[3,1,0]}}"));
        assert(doc.find(*original)->transform.position[0]==3&&approvals==2);
        assert(reply(scope,"{\"kind\":\"call\",\"tool\":\"entity_delete_subtree\",\"arguments\":{\"id\":\""+std::to_string(*original)+"\"}}"));
        assert(scope.state()==RunState::Blocked&&doc.find(*original));
    }
    {
        MobileAgentScope scope(doc,true,Mode::FullPower,CreatePrimitives|DeleteNew,false,"m","","Create and remove new object",approve,isCancelled,persist);
        assert(reply(scope,R"({"kind":"call","tool":"entity_create_cube","arguments":{"name":"Temporary","parent":null}})"));
        auto id=doc.entities().back().id;
        assert(reply(scope,"{\"kind\":\"call\",\"tool\":\"entity_delete_subtree\",\"arguments\":{\"id\":\""+std::to_string(id)+"\"}}"));
        assert(!doc.find(id)&&doc.find(*original)&&scope.edits()==2);
    }
    {
        MobileAgentScope scope(doc,true,Mode::Ask,CreatePrimitives,false,"m","","Make cube",[](auto&,auto&){return false;},isCancelled,persist);
        const auto count=doc.entities().size();
        assert(reply(scope,R"({"kind":"call","tool":"entity_create_cube","arguments":{"name":"Denied","parent":null}})"));
        assert(scope.state()==RunState::Blocked&&doc.entities().size()==count);
    }
    {
        MobileAgentScope scope(doc,true,Mode::Auto,CreatePrimitives,false,"m","","Make cube",approve,isCancelled,persist);
        const auto count=doc.entities().size();
        auto pending=scope.next();assert(pending);cancelled=true;
        assert(!scope.accept(pending->ticket,{true,R"({"kind":"call","tool":"entity_create_cube","arguments":{"name":"Cancelled","parent":null}})",{}}));
        assert(scope.state()==RunState::Cancelled&&doc.entities().size()==count);cancelled=false;
    }
    {
        MobileAgentScope scope(doc,true,Mode::Auto,CreatePrimitives,false,"m","","Put api key: sk-exposed in name",approve,isCancelled,persist);
        assert(!scope.next()&&scope.state()==RunState::Blocked);
    }
    {
        MobileAgentScope scope(doc,true,Mode::FullPower,CreatePrimitives,false,"m","","Build",approve,isCancelled,[]{return false;});
        assert(reply(scope,R"({"kind":"call","tool":"entity_create_cube","arguments":{"name":"Not saved","parent":null}})"));
        assert(scope.edits()==1&&!scope.next()&&scope.message().find("autosave failed")!=std::string::npos);
    }
    std::cout<<"Mobile tool scope passed: Ask/Auto/Full Power, exact new IDs, explicit selected scope, secret and cancellation gates, save failure stop\n";
}
