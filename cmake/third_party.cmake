# Сторонние библиотеки вьювера. Скачиваются один раз при первой настройке сборки
# (нужен интернет) и дальше лежат в build/.../_deps.
include(FetchContent)

# GLFW — окно, клавиатура, мышь
set(GLFW_BUILD_EXAMPLES OFF CACHE BOOL "" FORCE)
set(GLFW_BUILD_TESTS OFF CACHE BOOL "" FORCE)
set(GLFW_BUILD_DOCS OFF CACHE BOOL "" FORCE)
set(GLFW_INSTALL OFF CACHE BOOL "" FORCE)
FetchContent_Declare(glfw
    GIT_REPOSITORY https://github.com/glfw/glfw.git
    GIT_TAG 3.4
    GIT_SHALLOW TRUE)

# Dear ImGui — интерфейс. Своего CMake у него нет, поэтому цель описана ниже.
FetchContent_Declare(imgui
    GIT_REPOSITORY https://github.com/ocornut/imgui.git
    GIT_TAG v1.92.9
    GIT_SHALLOW TRUE)

FetchContent_MakeAvailable(glfw imgui)

add_library(imgui STATIC
    ${imgui_SOURCE_DIR}/imgui.cpp
    ${imgui_SOURCE_DIR}/imgui_draw.cpp
    ${imgui_SOURCE_DIR}/imgui_tables.cpp
    ${imgui_SOURCE_DIR}/imgui_widgets.cpp
    ${imgui_SOURCE_DIR}/backends/imgui_impl_glfw.cpp
    ${imgui_SOURCE_DIR}/backends/imgui_impl_opengl3.cpp)
target_include_directories(imgui SYSTEM PUBLIC ${imgui_SOURCE_DIR} ${imgui_SOURCE_DIR}/backends)
target_link_libraries(imgui PUBLIC glfw)

# glad — загрузчик функций OpenGL. Это один заголовок, он лежит внутри GLFW (deps/glad/gl.h).
file(WRITE ${CMAKE_BINARY_DIR}/glad_gl.c "#define GLAD_GL_IMPLEMENTATION\n#include <glad/gl.h>\n")
add_library(glad STATIC ${CMAKE_BINARY_DIR}/glad_gl.c)
target_include_directories(glad SYSTEM PUBLIC ${glfw_SOURCE_DIR}/deps)
