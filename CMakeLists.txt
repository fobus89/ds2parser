cmake_minimum_required(VERSION 3.20)
project(ds2parser VERSION 1.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

add_executable(ds2parser src/main.cpp)

target_include_directories(ds2parser PRIVATE 
    src/common src/manifest src/scripts_obsp src/catalog src/upak src/assets
    src/mesh src/material src/texture src/skeleton src/anim src/world src/terrain src/gltf src/upscale src/mcp src/report src/viewer)

# zlib: распаковка пакетов .obp из media.upak
find_package(ZLIB REQUIRED)

# GLFW, Dear ImGui, glad — для вьювера; Real-ESRGAN — программа для улучшения текстур
include(cmake/third_party.cmake)
target_compile_definitions(ds2parser PRIVATE DS2_UPSCALER_DIR="${realesrgan_SOURCE_DIR}")

target_link_libraries(ds2parser PRIVATE ZLIB::ZLIB imgui glad)

if(MSVC)
    # /utf-8: русские комментарии в исходниках
    target_compile_options(ds2parser PRIVATE /utf-8 /W4)
else()
    target_compile_options(ds2parser PRIVATE -Wall -Wextra)
endif()
