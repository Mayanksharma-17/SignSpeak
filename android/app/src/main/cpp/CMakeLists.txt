cmake_minimum_required(VERSION 3.22.1)
project(signspeak_jni LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

get_filename_component(ANDROID_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/../../../.." ABSOLUTE)
get_filename_component(SIGNSPEAK_ROOT "${ANDROID_ROOT}/.." ABSOLUTE)
set(THIRD_PARTY "${ANDROID_ROOT}/third_party")

# 1. Bundled SQLite3 C amalgamation
add_library(sqlite3_ndk STATIC
  "${THIRD_PARTY}/sqlite/sqlite3.c"
)
target_include_directories(sqlite3_ndk PUBLIC "${THIRD_PARTY}/sqlite")
target_compile_definitions(sqlite3_ndk PRIVATE
  SQLITE_THREADSAFE=1
  SQLITE_DEFAULT_MEMSTATUS=0
  HAVE_USLEEP=1
)

# 2. Bundled JsonCpp
add_library(jsoncpp_ndk STATIC
  "${THIRD_PARTY}/jsoncpp/src/lib_json/json_reader.cpp"
  "${THIRD_PARTY}/jsoncpp/src/lib_json/json_value.cpp"
  "${THIRD_PARTY}/jsoncpp/src/lib_json/json_writer.cpp"
)
target_include_directories(jsoncpp_ndk PUBLIC "${THIRD_PARTY}/jsoncpp/include")
target_compile_features(jsoncpp_ndk PUBLIC cxx_std_17)

# 3. Prebuilt per-ABI libsodium static library
if(ANDROID_ABI STREQUAL "arm64-v8a")
  set(SODIUM_PREFIX "${THIRD_PARTY}/libsodium/libsodium-android-armv8-a+crypto")
elseif(ANDROID_ABI STREQUAL "armeabi-v7a")
  set(SODIUM_PREFIX "${THIRD_PARTY}/libsodium/libsodium-android-armv7-a")
elseif(ANDROID_ABI STREQUAL "x86_64")
  set(SODIUM_PREFIX "${THIRD_PARTY}/libsodium/libsodium-android-westmere")
else()
  message(FATAL_ERROR "Unsupported ANDROID_ABI: ${ANDROID_ABI}")
endif()

add_library(sodium_ndk STATIC IMPORTED)
set_target_properties(sodium_ndk PROPERTIES
  IMPORTED_LOCATION "${SODIUM_PREFIX}/lib/libsodium.a"
  INTERFACE_INCLUDE_DIRECTORIES "${SODIUM_PREFIX}/include"
)

# 4. Core C++20 SignSpeak backend (shared cleanly with desktop Linux build)
add_library(signspeak_core STATIC
  "${SIGNSPEAK_ROOT}/src/config/config_loader.cpp"
  "${SIGNSPEAK_ROOT}/src/security/crypto_utils.cpp"
  "${SIGNSPEAK_ROOT}/src/security/auth_service.cpp"
  "${SIGNSPEAK_ROOT}/src/storage/database.cpp"
  "${SIGNSPEAK_ROOT}/src/preferences/prefs_service.cpp"
  "${SIGNSPEAK_ROOT}/src/alerts/alert_service.cpp"
  "${SIGNSPEAK_ROOT}/src/isl/normalizer.cpp"
  "${SIGNSPEAK_ROOT}/src/isl/one_euro_filter.cpp"
  "${SIGNSPEAK_ROOT}/src/isl/lstm_classifier.cpp"
  "${SIGNSPEAK_ROOT}/src/isl/translator.cpp"
  "${SIGNSPEAK_ROOT}/src/app/signspeak_app.cpp"
  "${SIGNSPEAK_ROOT}/src/app/signspeak_c_api.cpp"
)
target_include_directories(signspeak_core PUBLIC "${SIGNSPEAK_ROOT}/src")
target_link_libraries(signspeak_core PUBLIC sqlite3_ndk jsoncpp_ndk sodium_ndk)
target_compile_options(signspeak_core PRIVATE -O2 -Wall -Wextra)

# 5. JNI entry library loaded by Kotlin via System.loadLibrary("signspeak_jni")
add_library(signspeak_jni SHARED
  signspeak_jni.cpp
)
target_link_libraries(signspeak_jni PRIVATE signspeak_core log)
