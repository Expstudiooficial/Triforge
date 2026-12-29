#ifdef _WIN32
#include "triforge/live_agent_pipe.hpp"
#include <future>
#include <iostream>
#include <stdexcept>
using namespace triforge::agent;
using namespace std::chrono_literals;
void check(bool v,const char* m){if(!v)throw std::runtime_error(m);}
bool ok(const std::string& s){auto p=engine::parseJson(s);auto o=p.value.find("ok");return p.ok&&o&&o->boolean;}
int main(){
    triforge::editor::Document doc;LiveBridge bridge(doc,Mode::Auto);LocalPipe pipe(bridge);
    check(pipe.started(),"pipe start");
    auto endpoint=pipe.endpoint();
    check(!ok(localPipeRequest("\\\\otherhost\\pipe\\TriForge-00000000000000000000000000000000","{}")),"remote name refused");
    auto call=[&](const std::string& req){
        auto f=std::async(std::launch::async,[&]{return localPipeRequest(endpoint,req);});
        auto deadline=std::chrono::steady_clock::now()+10s;
        while(f.wait_for(1ms)!=std::future_status::ready&&std::chrono::steady_clock::now()<deadline)bridge.pump(1);
        return f.get();
    };
    check(ok(call(R"({"operation":"list"})")),"catalog");
    check(ok(call(R"({"operation":"call","name":"entity_create_cube","arguments":{"name":"Pipe cube","parent":null}})"))&&doc.entities().size()==1,"real live edit via pipe");
    check(!ok(call(R"({"operation":"call","name":"entity_delete_subtree","arguments":{"id":"1"}})"))&&doc.entities().size()==1,"mode guard");
    pipe.stop();
    check(!ok(localPipeRequest(endpoint,R"({"operation":"list"})")),"stop disconnected");
    std::cout<<"PASS current-user local Win32 pipe -> owner-thread bridge -> live Document\n";
}
#endif
