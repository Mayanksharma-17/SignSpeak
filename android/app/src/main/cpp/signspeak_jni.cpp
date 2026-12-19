#include <jni.h>
#include <unistd.h>

#include <string>

#include "app/signspeak_c_api.h"

extern "C" {

JNIEXPORT jlong JNICALL
Java_com_signspeak_app_nativebridge_SignSpeakBridge_nativeCreate(
    JNIEnv* env, jclass /*clazz*/, jstring jBaseDir, jstring jConfigRelPath) {
  if (!jBaseDir || !jConfigRelPath) return 0;
  const char* baseDir = env->GetStringUTFChars(jBaseDir, nullptr);
  const char* cfgPath = env->GetStringUTFChars(jConfigRelPath, nullptr);

  if (baseDir && *baseDir) {
    // Ensure relative config paths (data/, models/, database) resolve inside filesDir/signspeak.
    ::chdir(baseDir);
  }
  SignSpeakHandle* handle = ss_create(cfgPath);

  if (baseDir) env->ReleaseStringUTFChars(jBaseDir, baseDir);
  if (cfgPath) env->ReleaseStringUTFChars(jConfigRelPath, cfgPath);
  return reinterpret_cast<jlong>(handle);
}

JNIEXPORT jstring JNICALL
Java_com_signspeak_app_nativebridge_SignSpeakBridge_nativeCallJson(
    JNIEnv* env, jclass /*clazz*/, jlong handlePtr, jstring jReqJson) {
  auto* handle = reinterpret_cast<SignSpeakHandle*>(handlePtr);
  const char* req = jReqJson ? env->GetStringUTFChars(jReqJson, nullptr) : "{}";
  char* resp = ss_call_json(handle, req ? req : "{}");
  if (jReqJson && req) env->ReleaseStringUTFChars(jReqJson, req);

  jstring out = env->NewStringUTF(resp ? resp : "{\"ok\":false,\"error\":\"null_response\"}");
  if (resp) ss_free_string(resp);
  return out;
}

JNIEXPORT void JNICALL
Java_com_signspeak_app_nativebridge_SignSpeakBridge_nativeDestroy(
    JNIEnv* /*env*/, jclass /*clazz*/, jlong handlePtr) {
  auto* handle = reinterpret_cast<SignSpeakHandle*>(handlePtr);
  if (handle) {
    ss_destroy(handle);
  }
}

}  // extern "C"
