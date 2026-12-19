#pragma once

#ifdef __cplusplus
extern "C" {
#endif

/// Opaque handle to a SignSpeakApp instance (reusable by Python preview & Android JNI).
typedef struct SignSpeakHandle SignSpeakHandle;

/// Creates the backend instance from app_config.json. Caller owns handle via ss_destroy().
SignSpeakHandle* ss_create(const char* config_path);
void ss_destroy(SignSpeakHandle* h);

/// Executes one JSON action request and returns a newly allocated JSON string.
/// Caller must free the returned string using ss_free_string().
char* ss_call_json(SignSpeakHandle* h, const char* request_json);
void ss_free_string(char* str);

#ifdef __cplusplus
}  // extern "C"
#endif
