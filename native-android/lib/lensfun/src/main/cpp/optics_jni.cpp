/* GPL-3.0-only. Owned opaque handles and checked direct-buffer ranges. */
#include "optics_core.h"
#include <jni.h>
#include <atomic>
#include <cstdint>
#include <mutex>
#include <unordered_map>
#include <stdexcept>
#define JNI(ret,name) extern "C" JNIEXPORT ret JNICALL Java_com_spectrafilm_lensfun_Lensfun_##name
namespace {
std::mutex handlesMutex;
std::unordered_map<jlong,std::shared_ptr<sfoptics::Plan>> handles;
std::atomic<jlong> nextHandle{1};
void error(JNIEnv* env,const std::exception& e){if(env->ExceptionCheck())return;const auto cls=env->FindClass(dynamic_cast<const std::bad_alloc*>(&e)?"java/lang/OutOfMemoryError":"java/lang/IllegalArgumentException");if(cls)env->ThrowNew(cls,e.what());}
std::string text(JNIEnv* env,jstring s){if(!s)return {};if(env->GetStringUTFLength(s)>4096)throw std::invalid_argument("Lensfun text exceeds limit");const char* p=env->GetStringUTFChars(s,nullptr);if(!p)throw std::bad_alloc();std::string out(p);env->ReleaseStringUTFChars(s,p);return out;}
std::shared_ptr<sfoptics::Plan> plan(jlong id){std::lock_guard<std::mutex> g(handlesMutex);auto p=handles.find(id);if(p==handles.end())throw std::invalid_argument("Lensfun plan is closed");return p->second;}
float* pixels(JNIEnv* env,jobject b,const sfoptics::Plan& p,bool writable){
 if(!b)throw std::invalid_argument("Lensfun buffer is null");
 auto base=env->GetDirectBufferAddress(b);const auto cap=env->GetDirectBufferCapacity(b);const uint64_t bytes=uint64_t(p.width)*p.height*12;
 if(!base||cap<0)throw std::invalid_argument("Lensfun requires a direct RGB buffer");
 const auto cls=env->GetObjectClass(b);if(!cls)throw std::runtime_error("Cannot inspect Lensfun buffer");
 const auto getPosition=env->GetMethodID(cls,"position","()I"),getLimit=env->GetMethodID(cls,"limit","()I"),isReadOnly=env->GetMethodID(cls,"isReadOnly","()Z");env->DeleteLocalRef(cls);
 if(!getPosition||!getLimit||!isReadOnly||env->ExceptionCheck())throw std::runtime_error("Cannot inspect Lensfun buffer window");
 const jint position=env->CallIntMethod(b,getPosition),limit=env->CallIntMethod(b,getLimit);const bool readOnly=env->CallBooleanMethod(b,isReadOnly);
 if(env->ExceptionCheck())throw std::runtime_error("Cannot inspect Lensfun buffer state");
 if(position<0||limit<position||limit>cap||uint64_t(limit-position)<bytes)throw std::invalid_argument("Lensfun RGB window is truncated");
 if(writable&&readOnly)throw std::invalid_argument("Lensfun destination is read-only");
 auto ptr=static_cast<unsigned char*>(base)+position;if(reinterpret_cast<uintptr_t>(ptr)%alignof(float))throw std::invalid_argument("Lensfun RGB window is not float-aligned");
 return reinterpret_cast<float*>(ptr);
}
}
JNI(jstring,cameras)(JNIEnv* e,jobject,jstring dir){try{return e->NewStringUTF(sfoptics::database(text(e,dir))->cameras().c_str());}catch(const std::exception& x){error(e,x);return nullptr;}}
JNI(jstring,lenses)(JNIEnv* e,jobject,jstring dir,jstring cam){try{return e->NewStringUTF(sfoptics::database(text(e,dir))->lenses(text(e,cam)).c_str());}catch(const std::exception& x){error(e,x);return nullptr;}}
JNI(jstring,resolve)(JNIEnv* e,jobject,jstring dir,jstring make,jstring model,jstring lm,jstring lens,jstring co,jstring lo){try{return e->NewStringUTF(sfoptics::database(text(e,dir))->resolve(text(e,make),text(e,model),text(e,lm),text(e,lens),text(e,co),text(e,lo)).c_str());}catch(const std::exception& x){error(e,x);return nullptr;}}
JNI(jlong,prepare)(JNIEnv* e,jobject,jstring dir,jstring cam,jstring lens,jdouble focal,jdouble aperture,jdouble distance,jint w,jint h,jint o,jboolean dist,jboolean vign,jboolean crop){try{auto p=std::make_shared<sfoptics::Plan>(sfoptics::database(text(e,dir)),text(e,cam),text(e,lens),focal,aperture,distance,w,h,o,dist,vign,crop);std::lock_guard<std::mutex> g(handlesMutex);const jlong id=nextHandle.fetch_add(1);if(id<=0)throw std::overflow_error("Lensfun handle space exhausted");handles.emplace(id,std::move(p));return id;}catch(const std::exception& x){error(e,x);return 0;}}
JNI(jint,flags)(JNIEnv* e,jobject,jlong id){try{return plan(id)->enabled;}catch(const std::exception& x){error(e,x);return 0;}}
JNI(void,colorRows)(JNIEnv* e,jobject,jlong id,jobject buffer,jint first,jint count){try{const auto p=plan(id);p->color_rows(pixels(e,buffer,*p,true),first,count);}catch(const std::exception& x){error(e,x);}}
JNI(void,geometryRows)(JNIEnv* e,jobject,jlong id,jobject src,jobject dst,jint first,jint count){try{const auto p=plan(id);const auto a=pixels(e,src,*p,false),b=pixels(e,dst,*p,true);const uintptr_t sa=reinterpret_cast<uintptr_t>(a),sb=reinterpret_cast<uintptr_t>(b);const uint64_t bytes=uint64_t(p->width)*p->height*12;if(sa<sb+bytes&&sb<sa+bytes)throw std::invalid_argument("Lensfun source and destination overlap");p->geometry_rows(a,b,first,count);}catch(const std::exception& x){error(e,x);}}
JNI(void,close)(JNIEnv*,jobject,jlong id){std::lock_guard<std::mutex> g(handlesMutex);handles.erase(id);}
