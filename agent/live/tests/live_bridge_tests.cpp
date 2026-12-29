#include "triforge/live_agent_bridge.hpp"
#include <atomic>
#include <future>
#include <iostream>
#include <stdexcept>
using namespace triforge::agent;
using namespace std::chrono_literals;
void check(bool v,const char* msg){if(!v)throw std::runtime_error(msg);}
bool ok(const std::string& s){auto p=engine::parseJson(s);auto o=p.value.find("ok");return p.ok&&o&&o->boolean;}
int main(){
    triforge::editor::Document doc;bool approved=false,locked=false;int changes=0,asks=0;
    const auto ui=std::this_thread::get_id();
    LiveBridge bridge(doc,Mode::Ask,[&](auto&,auto&){check(std::this_thread::get_id()==ui,"approval thread");++asks;return approved;},{},[&](auto& d)->std::optional<std::string>{check(std::this_thread::get_id()==ui,"gate thread");if(locked&&d.risk!=Risk::Read)return "Editor busy";return {};},[&](auto&){++changes;});
    const std::string create=R"({"operation":"call","name":"entity_create_cube","arguments":{"name":"Live cube","parent":null}})";
    auto run=[&](std::string request){
        auto f=std::async(std::launch::async,[&]{return bridge.submit(request);});
        auto deadline=std::chrono::steady_clock::now()+2s;
        while(f.wait_for(1ms)!=std::future_status::ready&&std::chrono::steady_clock::now()<deadline)bridge.pump(1);
        return f.get();
    };
    check(!ok(bridge.submit(create)),"owner submit refused");
    check(ok(run(R"({"operation":"list"})")),"catalog");
    check(!ok(run(create))&&asks==1&&doc.entities().empty(),"ask denial");
    approved=true;
    check(ok(run(create))&&asks==2&&doc.entities().size()==1&&changes==1,"owner doc actually created");
    bridge.setMode(Mode::Auto);locked=true;
    check(!ok(run(create))&&doc.entities().size()==1,"gate denies mutation");
    locked=false;
    check(ok(run(create))&&doc.entities().size()==2,"auto");
    check(!ok(run(R"({"operation":"call","name":"entity_delete_subtree","arguments":{"id":"1"}})")),"auto denies destructive");
    bridge.setMode(Mode::FullPower);
    check(ok(run(R"({"operation":"call","name":"history_undo","arguments":{}})"))&&doc.entities().size()==1,"full power undo");
    check(!ok(run(R"({"operation":"call","name":"system_shell","arguments":{}})")),"shell never available");
    auto timed=std::async(std::launch::async,[&]{return bridge.submit(create,10ms);});
    check(!ok(timed.get())&&bridge.pump()==0&&doc.entities().size()==1,"timeout does not execute later");
    auto pending=std::async(std::launch::async,[&]{return bridge.submit(create);});
    bridge.stop();check(!ok(pending.get())&&bridge.pump()==0,"stop cancels");
    auto wrong=std::async(std::launch::async,[&]{try{bridge.setMode(Mode::Auto);}catch(const std::logic_error&){return true;}return false;});
    check(wrong.get(),"wrong owner rejected");
    std::cout<<"PASS live bridge: actual editor Document, owner-thread approval, mode/gate, queue timeout cancellation, undo, shutdown\n";
}
