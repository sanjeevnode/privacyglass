cmake_minimum_required(VERSION 3.24)

# CI passes -DAPP_VERSION=<x.y.z> derived from the run number; local builds get 0.0.0.
if(NOT DEFINED APP_VERSION)
  set(APP_VERSION "0.0.0")
endif()
project(PrivacyGlass VERSION ${APP_VERSION} LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

include(${CMAKE_SOURCE_DIR}/cmake/EmbedAssets.cmake)
set(WEB_ASSETS_HEADER ${CMAKE_BINARY_DIR}/generated/WebAssets.h)
embed_web_assets(${WEB_ASSETS_HEADER}
  web/selectors.js
  web/privacy.css
  web/privacy.js
  web/test_privacy.js)

# Parse APP_VERSION directly rather than relying on PROJECT_VERSION_*: a missing
# component leaves those empty, which emits "1,,,0" and fails the RC compiler.
string(REGEX MATCH "^([0-9]+)\\.([0-9]+)\\.([0-9]+)" _v "${APP_VERSION}")
if(_v)
  set(VER_MAJOR ${CMAKE_MATCH_1})
  set(VER_MINOR ${CMAKE_MATCH_2})
  set(VER_PATCH ${CMAKE_MATCH_3})
else()
  set(VER_MAJOR 0)
  set(VER_MINOR 0)
  set(VER_PATCH 0)
endif()
set(APP_VERSION_FULL "${VER_MAJOR}.${VER_MINOR}.${VER_PATCH}")
message(STATUS "App version: ${APP_VERSION_FULL}")

set(COMMON_SOURCES
  src/links/LinkPolicy.cpp
  src/privacy/PrivacyManager.cpp
  src/selfcheck/NativeChecks.cpp
  src/settings/Hotkey.cpp
  src/settings/Settings.cpp
  src/webview/Bootstrap.cpp
  src/window/UnreadCount.cpp
  ${WEB_ASSETS_HEADER})

if(WIN32)
  include(cmake/Windows.cmake)
else()
  include(cmake/Linux.cmake)
endif()
