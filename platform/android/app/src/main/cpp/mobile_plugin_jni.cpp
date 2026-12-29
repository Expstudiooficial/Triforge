#include "mobile_plugin_registry.hpp"
#include "mobile_session.hpp"
#include <jni.h>
#include <cstdint>
#include <stdexcept>
using namespace triforge::mobile;
namespace {
std::string bytes(JNIEnv* env,jbyteArray data,std::size_t max){
    if(!data)throw std::runtime_error("Missing input");
    auto n=env->GetArrayLength(data);if(n<0||std::size_t(n)>max)throw std::runtime_error("Input exceeds limit");
    std::string out(std::size_t(n),'\0');if(n)env->GetByteArrayRegion(data,0,n,reinterpret_cast<jbyte*>(out.data()));
    if(env->ExceptionCheck())throw std::runtime_error("Input unavailable");
    return out;
}
jbyteArray raw(JNIEnv* env,std::string_view s){
    auto n=static_cast<jsize>(s.size());auto out=env->NewByteArray(n);if(out&&n)env->SetByteArrayRegion(out,0,n,reinterpret_cast<const jbyte*>(s.data()));return out;
}
}
extern "C" {
JNIEXPORT jbyteArray JNICALL Java_com_expstudio_triforge_MobilePluginNative_inspect(JNIEnv* env,jclass,jbyteArray manifest){
    try{return raw(env,pluginInspectionJson(inspectPluginManifest(bytes(env,manifest,32u*1024u))));}
    catch(...){if(env->ExceptionCheck())return nullptr;return raw(env,"{\"ok\":false,\"error\":\"Plugin input unavailable\"}");}
}
JNIEXPORT jbyteArray JNICALL Java_com_expstudio_triforge_MobilePluginNative_invoke(JNIEnv* env,jclass,jlong handle,jbyteArray manifest,jbyteArray command,jboolean trustedEnabled){
    try{
        if(!handle)return raw(env,pluginResultJson({false,"Editor closed"},false));
        auto& session=*reinterpret_cast<Session*>(static_cast<std::uintptr_t>(handle));
        if(!session.canAutosave())return raw(env,pluginResultJson({false,"Original project protected; recover or import before plugin edits"},false));
        auto data=bytes(env,manifest,32u*1024u),id=bytes(env,command,48);
        auto result=invokePluginCommand(session.agentDocument(),data,id,trustedEnabled==JNI_TRUE);
        bool saved=result.ok&&session.save();if(result.ok&&!saved)result.message+="; autosave failed, export manually";
        return raw(env,pluginResultJson(result,saved));
    }catch(...){if(env->ExceptionCheck())return nullptr;return raw(env,pluginResultJson({false,"Plugin invocation failed"},false));}
}
}
