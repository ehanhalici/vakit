# Vakit. Ortak kod (src/, ui/) her hedefte aynıdır; yalnız giriş noktası değişir.
# Masaüstünde Makefile, Android'de android/build.gradle.kts bu dosyayı çağırır.
cmake_minimum_required(VERSION 3.22)
project(vakit C CXX)

if(NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE Release)
endif()
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_POSITION_INDEPENDENT_CODE ON)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)
find_package(Threads REQUIRED)

# --- Hesap motoru ---
file(GLOB SOFA_SRCS CONFIGURE_DEPENDS sofa/20231011/c/src/*.c)
list(FILTER SOFA_SRCS EXCLUDE REGEX "t_sofa_c\\.c$")
add_library(sofa STATIC ${SOFA_SRCS})
target_include_directories(sofa PUBLIC sofa/20231011/c/src)

file(GLOB CORE_SRCS CONFIGURE_DEPENDS src/*.cpp)
add_library(vakit_core STATIC ${CORE_SRCS})
target_compile_options(vakit_core PRIVATE -Wall -Wextra)
target_link_libraries(vakit_core PUBLIC sofa Threads::Threads)

# --- Arayüz ---
set(IMGUI_GL imgui/backends/imgui_impl_opengl3.cpp)
if(ANDROID)
  # ImGui'nin gölgelendiricisi doku yerini 16 bitle hesaplar; büyük haritada bantlar oluşur. 32 bite çıkarılır.
  file(READ ${IMGUI_GL} IMGUI_GL_SOURCE)
  string(REPLACE "precision mediump float" "precision highp float" IMGUI_GL_SOURCE "${IMGUI_GL_SOURCE}")
  set(IMGUI_GL ${CMAKE_CURRENT_BINARY_DIR}/imgui_impl_opengl3.cpp)
  file(GENERATE OUTPUT ${IMGUI_GL} CONTENT "${IMGUI_GL_SOURCE}")
endif()
add_library(imgui STATIC imgui/imgui.cpp imgui/imgui_draw.cpp imgui/imgui_tables.cpp imgui/imgui_widgets.cpp ${IMGUI_GL})
target_include_directories(imgui PUBLIC imgui imgui/backends)
# Yakın haritanın noktaları 16 bitlik dizinin sınırına dayanıyor; OpenGL ES'te bunu aşmanın başka yolu yok.
target_compile_definitions(imgui PUBLIC "ImDrawIdx=unsigned int")
if(ANDROID)
  target_compile_definitions(imgui PUBLIC IMGUI_IMPL_OPENGL_ES3)
  target_link_libraries(imgui PUBLIC GLESv3)
endif()

add_library(vakit_ui STATIC ui/app.cpp ui/gl.cpp ui/map.cpp)
target_compile_options(vakit_ui PRIVATE -Wall)
target_link_libraries(vakit_ui PUBLIC vakit_core imgui)

# --- Giriş noktası ---
if(ANDROID)
  add_subdirectory(android)
else()
  find_package(glfw3 REQUIRED)
  find_package(OpenGL REQUIRED)
  target_link_libraries(vakit_ui PUBLIC glfw OpenGL::GL)
  add_executable(main desktop/main.cpp imgui/backends/imgui_impl_glfw.cpp)
  target_compile_options(main PRIVATE -Wall)
  target_link_libraries(main PRIVATE vakit_ui ${CMAKE_DL_LIBS})
  # data/ programın yanında aranır.
  set_target_properties(main PROPERTIES RUNTIME_OUTPUT_DIRECTORY ${CMAKE_SOURCE_DIR})
endif()

# --- Testler: check hedefi hepsini çalıştırır ---
add_custom_target(check)
foreach(name settings timezone places sun moon hijri prayer diyanet widget)
  add_executable(test_${name} EXCLUDE_FROM_ALL tests/test_${name}.cpp)
  target_compile_options(test_${name} PRIVATE -Wall -Wextra)
  target_link_libraries(test_${name} PRIVATE vakit_core)
  add_custom_target(run_${name} COMMAND test_${name} WORKING_DIRECTORY ${CMAKE_SOURCE_DIR} VERBATIM)
  add_dependencies(check run_${name})
endforeach()

# src/moon_data.inc depoda durur; yalnız yeniden üretmek için (önce tools/fetch_moon_vectors.py).
add_executable(build_moon EXCLUDE_FROM_ALL tools/build_moon.cpp)
target_link_libraries(build_moon PRIVATE sofa)
