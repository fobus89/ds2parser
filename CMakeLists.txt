cmake_minimum_required(VERSION 3.20)
project(ds2parser VERSION 1.0 LANGUAGES C CXX)
set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

add_executable(ds2parser src/Main.cpp)
add_executable(d2parse src/main.cpp)