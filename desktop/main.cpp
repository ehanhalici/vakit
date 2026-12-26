// Masaüstü girişi: GLFW penceresi ve OpenGL. Arayüz ui/ içindedir.
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <stdexcept>
#include <string>

#include "imgui.h"
#include "imgui_impl_glfw.h"
#include "imgui_impl_opengl3.h"
#include <GLFW/glfw3.h>
#include "../src/settings.hpp"
#include "../ui/app.hpp"

namespace {

// data/ programın yanındadır; program hangi klasörden açılırsa açılsın bulunmalı.
std::string read_file(const char* name) {
    std::error_code error;  // /proc yoksa çalışılan klasöre bakılır
    const std::filesystem::path path = std::filesystem::read_symlink("/proc/self/exe", error).parent_path() / name;
    std::ifstream file(path, std::ios::binary);
    std::stringstream content;
    if (!file || !(content << file.rdbuf())) throw std::runtime_error(path.string() + " okunamadı");
    return content.str();
}

// İşletim sisteminin varsayılan yazı tipi; bulunamazsa boş.
std::string system_font() {
#ifdef __APPLE__
    return "/System/Library/Fonts/Helvetica.ttc";
#else
    std::string path;
    if (std::FILE* pipe = popen("fc-match -f '%{file}'", "r")) {
        char part[512];
        while (std::fgets(part, sizeof part, pipe)) path += part;
        pclose(pipe);
    }
    return path;
#endif
}

void run(GLFWwindow* window) {
    Host host;
    host.read_file = read_file;
    host.font = system_font();
    host.settings = vakit::config_directory();
    host.gl = glfwGetProcAddress;
    App app(host);
    app.load();
    app.create_graphics();
    while (!glfwWindowShouldClose(window)) {
        // Simge durumunda veya başka çalışma alanındaysa çizilmez; yalnız geri geldi mi diye bakılır.
        if (glfwGetWindowAttrib(window, GLFW_ICONIFIED) || !glfwGetWindowAttrib(window, GLFW_VISIBLE)) {
            glfwWaitEventsTimeout(1);
            app.woke(true);
            continue;
        }
        if (const double wait = app.wait(); wait > 0) {
            const double before = glfwGetTime();
            glfwWaitEventsTimeout(wait);
            // Olay, sürenin tam sonunda da gelmiş olabilir; o zaman da birkaç kare çizilir.
            app.woke(glfwGetTime() - before < 0.9 * wait);
        } else {
            glfwPollEvents();
        }
        ImGui_ImplOpenGL3_NewFrame();
        ImGui_ImplGlfw_NewFrame();
        ImGui::NewFrame();
        app.frame();
        ImGui::Render();
        int width, height;
        glfwGetFramebufferSize(window, &width, &height);
        glViewport(0, 0, width, height);
        glClear(GL_COLOR_BUFFER_BIT);
        ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());
        glfwSwapBuffers(window);
    }
}

}  // namespace

// `./main 390x844` o boyutta sabit bir pencere açar; telefon yerleşimlerini denemek için.
int main(int count, char** arguments) {
    int width = 1360, height = 860;
    const bool fixed = count > 1;
    if (fixed && (std::sscanf(arguments[1], "%dx%d", &width, &height) != 2 || width < 320 || height < 320)) {
        std::fprintf(stderr, "kullanım: %s [GENİŞLİKxYÜKSEKLİK], en az 320x320\n", arguments[0]);
        return 2;
    }
    if (!glfwInit()) return 1;
    glfwWindowHint(GLFW_RESIZABLE, !fixed);
    GLFWwindow* window = glfwCreateWindow(width, height, "Vakit", nullptr, nullptr);
    if (!window) return glfwTerminate(), 1;
    if (!fixed) glfwSetWindowSizeLimits(window, 320, 320, GLFW_DONT_CARE, GLFW_DONT_CARE);
    glfwMakeContextCurrent(window);
    glfwSwapInterval(1);
    ImGui::CreateContext();
    ImGui_ImplGlfw_InitForOpenGL(window, true);
    ImGui_ImplOpenGL3_Init("#version 130");
    ImGui::GetIO().IniFilename = nullptr;

    int status = 0;
    try {
        run(window);
    } catch (const std::exception& error) {
        std::fprintf(stderr, "vakit: %s\n", error.what());
        status = 1;
    }

    ImGui_ImplOpenGL3_Shutdown();
    ImGui_ImplGlfw_Shutdown();
    ImGui::DestroyContext();
    glfwDestroyWindow(window);
    glfwTerminate();
    return status;
}
