#include "triforge/providers.hpp"
#include <jni.h>
#include <algorithm>
#include <cstdint>
#include <limits>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>
#include <utility>

using namespace triforge::providers;
namespace {
constexpr std::size_t MaxBody=4u*1024u*1024u;
void wipe(char* data,std::size_t n) noexcept {volatile char* p=data;while(n--)*p++=0;}
struct Secret {
    std::string value;
    ~Secret(){if(!value.empty())wipe(value.data(),value.size());}
};
Session& get(jlong h){
    if(!h)throw std::runtime_error("Provider session closed");
    return *reinterpret_cast<Session*>(static_cast<std::uintptr_t>(h));
}
void fail(JNIEnv* env,const char* message){
    if(!env->ExceptionCheck()){
        auto type=env->FindClass("java/lang/IllegalArgumentException");
        if(type)env->ThrowNew(type,message);
    }
}
template<class T,class F>T call(JNIEnv* env,T fallback,F&& f) noexcept {
    try{return f();}
    catch(...){fail(env,"Provider operation failed or configuration invalid");return fallback;}
}
std::string bytes(JNIEnv* env,jbyteArray a,std::size_t max){
    if(!a)throw std::runtime_error("Null input");
    const auto len=env->GetArrayLength(a);
    if(len<0||static_cast<std::size_t>(len)>max)throw std::runtime_error("Input exceeds limit");
    std::string out(static_cast<std::size_t>(len),'\0');
    if(len)env->GetByteArrayRegion(a,0,len,reinterpret_cast<jbyte*>(out.data()));
    if(env->ExceptionCheck())throw std::runtime_error("Byte read failed");
    return out;
}
void clearBytes(JNIEnv* env,jbyteArray value) noexcept{
    if(!value||env->ExceptionCheck())return;
    static const jbyte zero[256]{};
    const auto length=env->GetArrayLength(value);
    for(jsize i=0;i<length;i+=256)env->SetByteArrayRegion(value,i,std::min<jsize>(256,length-i),zero);
}
jbyteArray raw(JNIEnv* env,std::string_view value){
    auto length=static_cast<jsize>(value.size());auto result=env->NewByteArray(length);
    if(result&&length)env->SetByteArrayRegion(result,0,length,reinterpret_cast<const jbyte*>(value.data()));
    return result;
}
jobjectArray rows(JNIEnv* env,const std::vector<std::string>& values){
    auto type=env->FindClass("[B");if(!type)return nullptr;
    auto array=env->NewObjectArray(static_cast<jsize>(values.size()),type,nullptr);
    for(std::size_t i=0;array&&i<values.size();++i){
        auto row=raw(env,values[i]);if(!row)return nullptr;
        env->SetObjectArrayElement(array,static_cast<jsize>(i),row);env->DeleteLocalRef(row);
        if(env->ExceptionCheck())return nullptr;
    }
    return array;
}
Transport bridge(JNIEnv* env,jobject transport){
    if(!transport)return {};
    auto type=env->GetObjectClass(transport);
    auto method=env->GetMethodID(type,"exchange","([BII[B[B)Lcom/expstudio/triforge/ProviderTransport$Result;");
    if(!method||env->ExceptionCheck())return {};
    return [=](const Request& r,std::string_view key)->Response{
        if(env->PushLocalFrame(12)<0){env->ExceptionClear();return {};}
        Response response;
        auto url=raw(env,r.url),secret=raw(env,key),body=raw(env,r.body);
        if(url&&secret&&body&&!env->ExceptionCheck()){
            auto object=env->CallObjectMethod(transport,method,url,static_cast<jint>(r.auth),static_cast<jint>(r.dialect),secret,body);
            // Never surface Java exceptions (they can contain URLs or input).
            if(env->ExceptionCheck())env->ExceptionClear();
            clearBytes(env,secret);
            if(object&&!env->ExceptionCheck()){
                auto resultType=env->GetObjectClass(object);
                auto statusField=env->GetFieldID(resultType,"status","I");
                auto bodyField=env->GetFieldID(resultType,"body","[B");
                if(statusField&&bodyField&&!env->ExceptionCheck()){
                    auto status=env->GetIntField(object,statusField);
                    auto data=static_cast<jbyteArray>(env->GetObjectField(object,bodyField));
                    if(data&&!env->ExceptionCheck()){
                        try{
                            response.status=status;response.body=bytes(env,data,MaxBody);
                            clearBytes(env,data);
                        }catch(...){response={};}
                    }
                }
            }
        }else if(secret&&!env->ExceptionCheck())clearBytes(env,secret);
        if(env->ExceptionCheck())env->ExceptionClear();
        env->PopLocalFrame(nullptr);
        return response;
    };
}
}
#define JNI_METHOD(name) Java_com_expstudio_triforge_ProviderNative_##name
extern "C" {
JNIEXPORT jlong JNICALL JNI_METHOD(open)(JNIEnv* env,jclass,jint p,jbyteArray key,jbyteArray custom,jboolean approved){
    return call<jlong>(env,0,[&](){
        if(p<0||p>4)throw std::runtime_error("Unknown provider");
        Secret secret;secret.value=bytes(env,key,8192);clearBytes(env,key);
        auto base=bytes(env,custom,1024);
        return static_cast<jlong>(reinterpret_cast<std::uintptr_t>(new Session(static_cast<Provider>(p),secret.value,std::move(base),approved==JNI_TRUE)));
    });
}
JNIEXPORT jbyteArray JNICALL JNI_METHOD(destination)(JNIEnv* env,jclass,jlong h){
    return call<jbyteArray>(env,nullptr,[&](){return raw(env,get(h).destination());});
}
JNIEXPORT jobjectArray JNICALL JNI_METHOD(refresh)(JNIEnv* env,jclass,jlong h,jobject transport){
    return call<jobjectArray>(env,nullptr,[&](){
        auto result=get(h).refresh(bridge(env,transport));
        std::vector<std::string> values{result.ok?"":result.error};
        if(result.ok)for(const auto& model:result.models){
            std::string row=model.id+'\n'+model.displayName;
            for(const auto& level:model.reasoningLevels)row+='\n'+level;
            values.push_back(std::move(row));
        }
        return rows(env,values);
    });
}
JNIEXPORT jobjectArray JNICALL JNI_METHOD(text)(JNIEnv* env,jclass,jlong h,jobject transport,jbyteArray model,jbyteArray prompt,jint tokens,jbyteArray effort){
    return call<jobjectArray>(env,nullptr,[&](){
        if(tokens<1||tokens>8192)return rows(env,{"error","Invalid output token limit"});
        auto result=get(h).sendText(bridge(env,transport),bytes(env,model,512),bytes(env,prompt,65536),static_cast<unsigned>(tokens),bytes(env,effort,64));
        return rows(env,{result.ok?"ok":"error",result.ok?result.text:result.error});
    });
}
JNIEXPORT void JNICALL JNI_METHOD(close)(JNIEnv*,jclass,jlong h){
    delete reinterpret_cast<Session*>(static_cast<std::uintptr_t>(h));
}
}
