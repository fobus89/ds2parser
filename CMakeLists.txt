cmake_minimum_required(VERSION 3.20)
project(ds2parser VERSION 1.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

add_executable(ds2parser src/main.cpp)

target_include_directories(ds2parser PRIVATE src/common)

if(MSVC)
    # /utf-8: русские комментарии в исходниках
    target_compile_options(ds2parser PRIVATE /utf-8 /W4)
else()
    target_compile_options(ds2parser PRIVATE -Wall -Wextra)
endif()
