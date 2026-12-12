# Сторонние библиотеки и программы вьювера. Скачиваются один раз при первой настройке сборки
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

# Real-ESRGAN — нейросеть для улучшения текстур. Это не библиотека, а готовая программа
# realesrgan-ncnn-vulkan с папкой моделей: вьювер запускает её отдельным процессом (src/upscale).
# Архив ~50 МБ. Считает на видеокарте; на Маке Vulkan уже внутри программы (MoltenVK), ставить ничего не нужно.
if(APPLE)
    set(realesrgan_system macos)
    set(realesrgan_hash e0ad05580abfeb25f8d8fb55aaf7bedf552c375b5b4d9bd3c8d59764d2cc333a)
elseif(UNIX)
    set(realesrgan_system ubuntu)
    set(realesrgan_hash e5aa6eb131234b87c0c51f82b89390f5e3e642b7b70f2b9bbe95b6a285a40c96)
endif()
if(realesrgan_system)
    if(POLICY CMP0135)
        cmake_policy(SET CMP0135 NEW) # время файлов — момент распаковки
    endif()
    FetchContent_Declare(realesrgan
        URL https://github.com/xinntao/Real-ESRGAN/releases/download/v0.2.5.0/realesrgan-ncnn-vulkan-20220424-${realesrgan_system}.zip
        URL_HASH SHA256=${realesrgan_hash})
    FetchContent_MakeAvailable(realesrgan)
    # в архиве у программы нет права на запуск
    file(CHMOD ${realesrgan_SOURCE_DIR}/realesrgan-ncnn-vulkan
        PERMISSIONS OWNER_READ OWNER_WRITE OWNER_EXECUTE GROUP_READ GROUP_EXECUTE WORLD_READ WORLD_EXECUTE)
endif()
