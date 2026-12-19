cmake_minimum_required(VERSION 3.16)
project(SignSpeak LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

# Export compile commands for IDEs and static analysis.
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

find_package(PkgConfig REQUIRED)
pkg_check_modules(SQLITE3 REQUIRED IMPORTED_TARGET sqlite3)
pkg_check_modules(SODIUM REQUIRED IMPORTED_TARGET libsodium)
pkg_check_modules(JSONCPP REQUIRED IMPORTED_TARGET jsoncpp)

# Pure backend library (designed to compile cleanly under Android NDK later).
add_library(signspeak_core STATIC
  src/config/config_loader.cpp
  src/security/crypto_utils.cpp
  src/security/auth_service.cpp
  src/storage/database.cpp
  src/preferences/prefs_service.cpp
  src/alerts/alert_service.cpp
  src/isl/normalizer.cpp
  src/isl/one_euro_filter.cpp
  src/isl/lstm_classifier.cpp
  src/isl/translator.cpp
  src/app/signspeak_app.cpp
)

target_include_directories(signspeak_core PUBLIC
  ${CMAKE_CURRENT_SOURCE_DIR}/src
)

target_link_libraries(signspeak_core PUBLIC
  PkgConfig::SQLITE3
  PkgConfig::SODIUM
  PkgConfig::JSONCPP
)

target_compile_options(signspeak_core PRIVATE
  -Wall -Wextra -Wpedantic -Wconversion
  $<$<CONFIG:Release>:-O2>
)

# Enable PIC so signspeak_core can also link into the shared C ABI library.
set_target_properties(signspeak_core PROPERTIES POSITION_INDEPENDENT_CODE ON)

# Shared C ABI library for local Python preview and future Android JNI bridge.
add_library(signspeak_shared SHARED src/app/signspeak_c_api.cpp)
target_link_libraries(signspeak_shared PRIVATE signspeak_core)

# Interactive CLI runner for testing the full backend without Android UI.
add_executable(signspeak_cli src/main.cpp)
target_link_libraries(signspeak_cli PRIVATE signspeak_core)

# Lightweight unit test suite.
enable_testing()
add_executable(signspeak_tests tests/test_main.cpp)
target_link_libraries(signspeak_tests PRIVATE signspeak_core)
add_test(NAME signspeak_unit_tests COMMAND signspeak_tests
         WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR})
