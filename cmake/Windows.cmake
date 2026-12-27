# The Win32 + WebView2 build.

# WebView2 SDK ships as a NuGet package; a .nupkg is just a zip, so FetchContent
# unpacks it directly. Avoids needing the nuget CLI (not installed on this machine).
include(FetchContent)
FetchContent_Declare(webview2
  URL https://www.nuget.org/api/v2/package/Microsoft.Web.WebView2/1.0.3351.48
  URL_HASH SHA256=ad98e9d951361e62b6edc137273ec1787242c5c28539c1a101f98a1e07d060f9
  DOWNLOAD_EXTRACT_TIMESTAMP TRUE)
FetchContent_MakeAvailable(webview2)

configure_file(src/version.rc.in ${CMAKE_BINARY_DIR}/generated/version.rc @ONLY)

add_executable(PrivacyGlass WIN32
  ${CMAKE_BINARY_DIR}/generated/version.rc
  src/main.cpp
  src/app/Application.cpp
  src/window/MainWindow.cpp
  src/window/TaskbarBadge.cpp
  src/webview/WebViewManager.cpp
  src/update/Updater.cpp
  ${COMMON_SOURCES}
)

target_include_directories(PrivacyGlass PRIVATE
  src
  ${CMAKE_BINARY_DIR}/generated
  ${webview2_SOURCE_DIR}/build/native/include)

# Static loader => single self-contained exe, no WebView2Loader.dll to ship.
target_link_libraries(PrivacyGlass PRIVATE
  ${webview2_SOURCE_DIR}/build/native/x64/WebView2LoaderStatic.lib
  version shlwapi comctl32 winhttp dwmapi)

target_compile_definitions(PrivacyGlass PRIVATE UNICODE _UNICODE NOMINMAX WIN32_LEAN_AND_MEAN)

# We supply our own manifest via the .rc; stop the linker adding a second one.
target_link_options(PrivacyGlass PRIVATE /MANIFEST:NO)

# Sources are UTF-8. Without this MSVC reads them as ANSI and any non-ASCII
# literal becomes mojibake ("About..." rendering as "Aboutâ€¦").
target_compile_options(PrivacyGlass PRIVATE /utf-8)
