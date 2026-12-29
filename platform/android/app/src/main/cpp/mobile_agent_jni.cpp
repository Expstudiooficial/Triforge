#include "mobile_agent_scope.hpp"
#include "mobile_session.hpp"
#include <jni.h>
#include <cstdint>
#include <memory>
#include <stdexcept>
#include <string>
#include <vector>

using triforge::mobile::MobileAgentScope;
using namespace triforge::agent;
namespace {
std::string bytes(JNIEnv* env,jbyteArray value,std::size_t max){
    if(!value)throw std::runtime_error("Missing input");
    auto size=env->GetArrayLength(value);
    if(size<0||static_cast<std::size_t>(size)>max)throw std::runtime_error("Input exceeds limit");
    std::string out(static_cast<std::size_t>(size),'\0');
    if(size)env->GetByteArrayRegion(value,0,size,reinterpret_cast<jbyte*>(out.data()));
    if(env->ExceptionCheck())throw std::runtime_error("Cannot read input");
    return out;
}
jbyteArray raw(JNIEnv* env,std::string_view value){
    auto n=static_cast<jsize>(value.size());auto out=env->NewByteArray(n);
    if(out&&n)env->SetByteArrayRegion(out,0,n,reinterpret_cast<const jbyte*>(value.data()));
    return out;
}
jobjectArray rows(JNIEnv* env,const std::vector<std::string>& values){
    auto type=env->FindClass("[B");if(!type)return nullptr;
    auto result=env->NewObjectArray(static_cast<jsize>(values.size()),type,nullptr);
    for(std::size_t i=0;result&&i<values.size();++i){
        auto v=raw(env,values[i]);if(!v)return nullptr;
        env->SetObjectArrayElement(result,static_cast<jsize>(i),v);env->DeleteLocalRef(v);
        if(env->ExceptionCheck())return nullptr;
    }
    return result;
}
template<class T,class F>T call(JNIEnv* env,T fallback,F&& f) noexcept{
    try{return f();}catch(...){
        if(!env->ExceptionCheck()){auto type=env->FindClass("java/lang/IllegalStateException");if(type)env->ThrowNew(type,"Mobile editor agent operation failed");}
        return fallback;
    }
}
struct Bridge {
    JNIEnv* env;
    jobject broker=nullptr;
    jmethodID approvalId=nullptr,cancelId=nullptr;
    std::unique_ptr<MobileAgentScope> scope;
    explicit Bridge(JNIEnv* e,jobject b):env(e){
        if(!b)throw std::runtime_error("Trusted approval broker required");
        auto type=env->GetObjectClass(b);
        approvalId=env->GetMethodID(type,"approve","([B[BI)Z");
        cancelId=env->GetMethodID(type,"cancelled","()Z");
        if(!approvalId||!cancelId||env->ExceptionCheck())throw std::runtime_error("Missing broker methods");
        broker=env->NewGlobalRef(b);if(!broker)throw std::runtime_error("Cannot retain broker");
    }
    ~Bridge(){scope.reset();if(broker)env->DeleteGlobalRef(broker);}
    bool cancelled() const{
        auto result=env->CallBooleanMethod(broker,cancelId);
        if(env->ExceptionCheck()){env->ExceptionClear();return true;}
        return result==JNI_TRUE;
    }
    bool approve(const Descriptor& d,const Json& args) const{
        if(cancelled())return false;
        if(env->PushLocalFrame(4)<0){env->ExceptionClear();return false;}
        auto name=raw(env,d.name),argument=raw(env,jsonEncode(args));
        bool result=false;
        if(name&&argument&&!env->ExceptionCheck())result=env->CallBooleanMethod(broker,approvalId,name,argument,static_cast<jint>(d.risk))==JNI_TRUE;
        if(env->ExceptionCheck()){env->ExceptionClear();result=false;}
        env->PopLocalFrame(nullptr);return result&&!cancelled();
    }
};
Bridge& get(JNIEnv* env,jlong h){
    if(!h)throw std::runtime_error("Closed remote agent");
    auto& bridge=*reinterpret_cast<Bridge*>(static_cast<std::uintptr_t>(h));bridge.env=env;return bridge;
}
}
#define JNI_METHOD(name) Java_com_expstudio_triforge_MobileAgentNative_##name
extern "C" {
JNIEXPORT jlong JNICALL JNI_METHOD(open)(JNIEnv* env,jclass,jlong editorHandle,jint mode,jint groups,jboolean selected,
        jbyteArray model,jbyteArray effort,jbyteArray goal,jobject broker){
    return call<jlong>(env,0,[&](){
        if(!editorHandle||mode<0||mode>2||groups<1||groups>31)throw std::runtime_error("Invalid permissions");
        auto* session=reinterpret_cast<triforge::mobile::Session*>(static_cast<std::uintptr_t>(editorHandle));
        auto bridge=std::make_unique<Bridge>(env,broker);auto* owner=bridge.get();
        bridge->scope=std::make_unique<MobileAgentScope>(session->agentDocument(),true,static_cast<Mode>(mode),static_cast<unsigned>(groups),
            selected==JNI_TRUE,bytes(env,model,512),bytes(env,effort,64),bytes(env,goal,16384),
            [owner](const auto& descriptor,const auto& args){return owner->approve(descriptor,args);},
            [owner](){return owner->cancelled();},[session](){return session->save();});
        return static_cast<jlong>(reinterpret_cast<std::uintptr_t>(bridge.release()));
    });
}
JNIEXPORT jobjectArray JNICALL JNI_METHOD(next)(JNIEnv* env,jclass,jlong h){
    return call<jobjectArray>(env,nullptr,[&](){
        auto r=get(env,h).scope->next();
        return r?rows(env,{std::to_string(r->ticket),r->model,r->effort,r->prompt,std::to_string(r->outputTokens)}):nullptr;
    });
}
JNIEXPORT jboolean JNICALL JNI_METHOD(accept)(JNIEnv* env,jclass,jlong h,jlong ticket,jboolean ok,jbyteArray response){
    return call<jboolean>(env,JNI_FALSE,[&](){
        auto data=bytes(env,response,64u*1024u);
        return get(env,h).scope->accept(static_cast<std::uint64_t>(ticket),
            {ok==JNI_TRUE,ok==JNI_TRUE?std::move(data):"",ok==JNI_TRUE?"":std::move(data)});
    });
}
JNIEXPORT jobjectArray JNICALL JNI_METHOD(info)(JNIEnv* env,jclass,jlong h){
    return call<jobjectArray>(env,nullptr,[&](){
        auto& run=*get(env,h).scope;
        return rows(env,{std::to_string(static_cast<int>(run.state())),run.message(),std::to_string(run.turns()),
            std::to_string(run.tools()),std::to_string(run.edits()),std::to_string(run.admittedTools()),run.audit()});
    });
}
JNIEXPORT void JNICALL JNI_METHOD(cancel)(JNIEnv* env,jclass,jlong h){
    call<int>(env,0,[&](){get(env,h).scope->cancel();return 1;});
}
JNIEXPORT void JNICALL JNI_METHOD(close)(JNIEnv* env,jclass,jlong h){
    if(h){auto* bridge=reinterpret_cast<Bridge*>(static_cast<std::uintptr_t>(h));bridge->env=env;delete bridge;}
}
}
