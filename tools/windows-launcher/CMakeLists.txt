cmake_minimum_required(VERSION 3.21)
project(SplashCompLauncher LANGUAGES CXX)

if(NOT WIN32)
    message(FATAL_ERROR "SplashCompLauncher is a Windows-only tool")
endif()

get_filename_component(NWIIU_REPO_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/../.." ABSOLUTE)

add_executable(splashcomp-launcher WIN32 main.cpp)
target_compile_features(splashcomp-launcher PRIVATE cxx_std_20)
target_compile_definitions(splashcomp-launcher PRIVATE
    UNICODE
    _UNICODE
    NOMINMAX
    "NWIIU_REPO_ROOT=L\"${NWIIU_REPO_ROOT}\"")
target_link_libraries(splashcomp-launcher PRIVATE comdlg32 shell32 user32 gdi32 ole32)
if(MSVC)
    target_compile_options(splashcomp-launcher PRIVATE /W4 /permissive- /EHsc /utf-8)
endif()
