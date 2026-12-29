#include "mobile_session.hpp"
#include <jni.h>
#include <cstdint>
#include <limits>
#include <stdexcept>
#include <string>
#include <vector>

using triforge::mobile::Session;
namespace {
Session& session(jlong h){
    if(!h)throw std::runtime_error("Editor session closed");
    return *reinterpret_cast<Session*>(static_cast<std::uintptr_t>(h));
}
void fail(JNIEnv* env,const char* message){
    if(!env->ExceptionCheck()){
        auto type=env->FindClass("java/lang/RuntimeException");
        if(type)env->ThrowNew(type,message);
    }
}
template<class T,class F>T call(JNIEnv* env,T fallback,F&& f) noexcept{
    try{return f();}
    catch(const std::exception&){fail(env,"Native editor operation failed");}
    catch(...){fail(env,"Unknown native editor failure");}
    return fallback;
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
jbyteArray raw(JNIEnv* env,std::string_view value){
    auto length=static_cast<jsize>(value.size());
    auto result=env->NewByteArray(length);
    if(result&&length)env->SetByteArrayRegion(result,0,length,reinterpret_cast<const jbyte*>(value.data()));
    return result;
}
}
#define JNI_METHOD(name) Java_com_expstudio_triforge_NativeSession_##name
extern "C" {
JNIEXPORT jlong JNICALL JNI_METHOD(open)(JNIEnv* env,jclass,jbyteArray path){
    return call<jlong>(env,0,[&](){
       auto p=bytes(env,path,4096);if(p.empty()||p.find('\0')!=p.npos)throw std::runtime_error("Invalid path");
       return static_cast<jlong>(reinterpret_cast<std::uintptr_t>(new Session(p)));
    });
}
JNIEXPORT void JNICALL JNI_METHOD(close)(JNIEnv*,jclass,jlong h){
    delete reinterpret_cast<Session*>(static_cast<std::uintptr_t>(h));
}
JNIEXPORT jboolean JNICALL JNI_METHOD(canAutosave)(JNIEnv* env,jclass,jlong h){
    return call<jboolean>(env,JNI_FALSE,[&](){return session(h).canAutosave();});
}
JNIEXPORT jbyteArray JNICALL JNI_METHOD(status)(JNIEnv* env,jclass,jlong h){
    return call<jbyteArray>(env,nullptr,[&](){return raw(env,session(h).status());});
}
JNIEXPORT jlongArray JNICALL JNI_METHOD(ids)(JNIEnv* env,jclass,jlong h){
    return call<jlongArray>(env,nullptr,[&](){
        const auto& entities=session(h).document().entities();
        std::vector<jlong> data;data.reserve(entities.size());
        for(const auto& e:entities)data.push_back(static_cast<jlong>(e.id));
        auto n=static_cast<jsize>(data.size());auto result=env->NewLongArray(n);
        if(result&&n)env->SetLongArrayRegion(result,0,n,data.data());
        return result;
    });
}
JNIEXPORT jobjectArray JNICALL JNI_METHOD(names)(JNIEnv* env,jclass,jlong h){
    return call<jobjectArray>(env,nullptr,[&](){
        const auto& doc=session(h).document();const auto& entities=doc.entities();
        auto byteType=env->FindClass("[B");if(!byteType)return static_cast<jobjectArray>(nullptr);
        auto result=env->NewObjectArray(static_cast<jsize>(entities.size()),byteType,nullptr);
        for(std::size_t i=0;result&&i<entities.size();++i){
            unsigned depth=0;auto p=entities[i].parent;
            while(p&&depth<12){++depth;auto e=doc.find(*p);p=e?e->parent:std::nullopt;}
            auto label=std::string(depth*2,' ')+entities[i].name;
            auto value=raw(env,label);if(!value)return static_cast<jobjectArray>(nullptr);
            env->SetObjectArrayElement(result,static_cast<jsize>(i),value);
            env->DeleteLocalRef(value);if(env->ExceptionCheck())return static_cast<jobjectArray>(nullptr);
        }
        return result;
    });
}
JNIEXPORT jlong JNICALL JNI_METHOD(selection)(JNIEnv* env,jclass,jlong h){
    return call<jlong>(env,0,[&](){return static_cast<jlong>(session(h).document().selection().value_or(0));});
}
JNIEXPORT jdoubleArray JNICALL JNI_METHOD(transform)(JNIEnv* env,jclass,jlong h){
    return call<jdoubleArray>(env,nullptr,[&](){
        const auto& d=session(h).document();auto id=d.selection();
        auto e=id?d.find(*id):nullptr;if(!e)return static_cast<jdoubleArray>(nullptr);
        jdouble a[9];for(int i=0;i<3;++i){a[i]=e->transform.position[i];a[i+3]=e->transform.rotationDegrees[i];a[i+6]=e->transform.scale[i];}
        auto result=env->NewDoubleArray(9);if(result)env->SetDoubleArrayRegion(result,0,9,a);return result;
    });
}
JNIEXPORT jboolean JNICALL JNI_METHOD(applyTransform)(JNIEnv* env,jclass,jlong h,jdoubleArray a){
    return call<jboolean>(env,JNI_FALSE,[&](){
        if(!a||env->GetArrayLength(a)!=9)return false;
        jdouble data[9];env->GetDoubleArrayRegion(a,0,9,data);
        if(env->ExceptionCheck())return false;
        triforge::editor::Transform t;
        for(int i=0;i<3;++i){t.position[i]=data[i];t.rotationDegrees[i]=data[i+3];t.scale[i]=data[i+6];}
        return session(h).applyTransform(t);
    });
}
JNIEXPORT jboolean JNICALL JNI_METHOD(rename)(JNIEnv* env,jclass,jlong h,jbyteArray name){
    return call<jboolean>(env,JNI_FALSE,[&](){return session(h).rename(bytes(env,name,1024));});
}
JNIEXPORT jboolean JNICALL JNI_METHOD(select)(JNIEnv* env,jclass,jlong h,jlong id){
    return call<jboolean>(env,JNI_FALSE,[&](){return session(h).select(static_cast<std::uint64_t>(id));});
}
JNIEXPORT jboolean JNICALL JNI_METHOD(create)(JNIEnv* env,jclass,jlong h,jint kind){
    return call<jboolean>(env,JNI_FALSE,[&](){return session(h).create(static_cast<unsigned>(kind));});
}
JNIEXPORT jboolean JNICALL JNI_METHOD(remove)(JNIEnv* env,jclass,jlong h){
    return call<jboolean>(env,JNI_FALSE,[&](){return session(h).removeSelection();});
}
JNIEXPORT jboolean JNICALL JNI_METHOD(duplicate)(JNIEnv* env,jclass,jlong h){
    return call<jboolean>(env,JNI_FALSE,[&](){return session(h).duplicateSelection();});
}
JNIEXPORT jboolean JNICALL JNI_METHOD(undo)(JNIEnv* env,jclass,jlong h){
    return call<jboolean>(env,JNI_FALSE,[&](){return session(h).undo();});
}
JNIEXPORT jboolean JNICALL JNI_METHOD(redo)(JNIEnv* env,jclass,jlong h){
    return call<jboolean>(env,JNI_FALSE,[&](){return session(h).redo();});
}
JNIEXPORT jboolean JNICALL JNI_METHOD(save)(JNIEnv* env,jclass,jlong h){
    return call<jboolean>(env,JNI_FALSE,[&](){return session(h).save();});
}
JNIEXPORT jboolean JNICALL JNI_METHOD(preset)(JNIEnv* env,jclass,jlong h,jint kind){
    return call<jboolean>(env,JNI_FALSE,[&](){return session(h).preset(static_cast<unsigned>(kind));});
}
JNIEXPORT jboolean JNICALL JNI_METHOD(importProject)(JNIEnv* env,jclass,jlong h,jbyteArray data){
    return call<jboolean>(env,JNI_FALSE,[&](){return session(h).importProject(bytes(env,data,4u*1024u*1024u));});
}
JNIEXPORT jbyteArray JNICALL JNI_METHOD(exportProject)(JNIEnv* env,jclass,jlong h){
    return call<jbyteArray>(env,nullptr,[&](){
        auto data=session(h).exportProject();return data?raw(env,*data):nullptr;
    });
}
JNIEXPORT jboolean JNICALL JNI_METHOD(pick)(JNIEnv* env,jclass,jlong h,jdouble u,jdouble v,jlong rev){
    return call<jboolean>(env,JNI_FALSE,[&](){return session(h).pick(u,v,static_cast<std::uint64_t>(rev));});
}
JNIEXPORT jboolean JNICALL JNI_METHOD(orbit)(JNIEnv* env,jclass,jlong h,jdouble dx,jdouble dy){
    return call<jboolean>(env,JNI_FALSE,[&](){return session(h).orbit(dx,dy);});
}
JNIEXPORT jboolean JNICALL JNI_METHOD(zoom)(JNIEnv* env,jclass,jlong h,jdouble wheel){
    return call<jboolean>(env,JNI_FALSE,[&](){return session(h).zoom(wheel);});
}
JNIEXPORT jintArray JNICALL JNI_METHOD(render)(JNIEnv* env,jclass,jlong h,jint width,jint height,jint quality){
    return call<jintArray>(env,nullptr,[&](){
        auto& s=session(h);if(!s.refresh(width,height,static_cast<unsigned>(quality)))return static_cast<jintArray>(nullptr);
        const auto& frame=s.frame();std::size_t n=frame.rgba.size()/4;
        std::vector<jint> pixels;pixels.reserve(n);
        for(std::size_t i=0;i<n;++i){auto at=4*i;
            auto argb=(std::uint32_t{frame.rgba[at+3]}<<24)|(std::uint32_t{frame.rgba[at]}<<16)|(std::uint32_t{frame.rgba[at+1]}<<8)|frame.rgba[at+2];
            pixels.push_back(static_cast<jint>(argb));}
        auto count=static_cast<jsize>(pixels.size());auto result=env->NewIntArray(count);
        if(result&&count)env->SetIntArrayRegion(result,0,count,pixels.data());
        return result;
    });
}
JNIEXPORT jintArray JNICALL JNI_METHOD(frameSize)(JNIEnv* env,jclass,jlong h){
    return call<jintArray>(env,nullptr,[&](){
        const auto& f=session(h).frame();jint a[2]={f.width,f.height};
        auto result=env->NewIntArray(2);if(result)env->SetIntArrayRegion(result,0,2,a);return result;
    });
}
JNIEXPORT jlong JNICALL JNI_METHOD(frameRevision)(JNIEnv* env,jclass,jlong h){
    return call<jlong>(env,0,[&](){return static_cast<jlong>(session(h).frameRevision());});
}
JNIEXPORT jint JNICALL JNI_METHOD(renderScale)(JNIEnv* env,jclass,jlong h){
    return call<jint>(env,1,[&](){return session(h).renderScale();});
}
JNIEXPORT jbyteArray JNICALL JNI_METHOD(renderBackend)(JNIEnv* env,jclass,jlong h){
    return call<jbyteArray>(env,nullptr,[&](){return raw(env,session(h).renderBackend());});
}
JNIEXPORT jdouble JNICALL JNI_METHOD(renderMilliseconds)(JNIEnv* env,jclass,jlong h){
    return call<jdouble>(env,0,[&](){return session(h).frame().milliseconds;});
}
}
