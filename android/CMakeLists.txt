# Android girişi; kökteki CMakeLists.txt çağırır.
find_package(game-activity REQUIRED CONFIG)

add_library(vakit SHARED main.cpp widget.cpp)
target_compile_options(vakit PRIVATE -Wall)
target_link_libraries(vakit PRIVATE vakit_ui game-activity::game-activity_static EGL android log)
# Java'nın çağırdığı giriş; başka yerden kullanılmadığı için bağlayıcı atmasın.
target_link_options(vakit PRIVATE -u Java_com_google_androidgamesdk_GameActivity_initializeNativeCode)
