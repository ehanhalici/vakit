// Masaüstü girişi: GLFW penceresi ve OpenGL. Arayüz ui/ içindedir.
#include <algorithm>
#include <cfloat>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <stdexcept>
#include <sstream>
#include <string>
#include <string_view>

#include <dlfcn.h>
#include <fcntl.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>

#include "imgui.h"
#include "imgui_impl_glfw.h"
#include "imgui_impl_opengl3.h"
#include <GLFW/glfw3.h>
#include "../src/settings.hpp"
#include "../ui/app.hpp"
#include "../ui/lale.hpp"
#include "../ui/text.hpp"
#include "alarm.hpp"
#include "sound.hpp"

namespace {

// data/ programın yanındadır; program hangi klasörden açılırsa açılsın bulunmalı. Dosya okunmaz, belleğe eşlenir:
// yalnız bakılan sayfaları yer tutar, gerekirse işletim sistemi geri alır. Program boyunca eşli kalır.
std::string_view map_file(const char* name) {
    std::error_code error;  // /proc yoksa çalışılan klasöre bakılır
    const std::filesystem::path path = std::filesystem::read_symlink("/proc/self/exe", error).parent_path() / name;
    const int file = open(path.c_str(), O_RDONLY);
    struct stat info {};
    void* const data = file >= 0 && fstat(file, &info) == 0 ? mmap(nullptr, std::size_t(info.st_size), PROT_READ, MAP_PRIVATE, file, 0) : MAP_FAILED;
    if (file >= 0) close(file);
    if (data == MAP_FAILED) throw std::runtime_error(path.string() + " okunamadı");
    return {static_cast<const char*>(data), std::size_t(info.st_size)};
}

// İşletim sisteminin varsayılan yazı tipi; okunamayan türdense ya da Türkçe harfleri yoksa sistemdeki en uygun başkası.
std::string system_font() {
#ifdef __APPLE__
    if (const std::string path = "/System/Library/Fonts/Helvetica.ttc"; usable_font(path)) return path;
#else
    bool told = false;
    for (const char* const command : {"fc-match -f '%{file}\n'", "fc-match -s -f '%{file}\n' :lang=tr"}) {
        std::string paths;
        if (std::FILE* pipe = popen(command, "r")) {
            char part[512];
            while (std::fgets(part, sizeof part, pipe)) paths += part;
            pclose(pipe);
        }
        std::istringstream lines(paths);
        for (std::string path; std::getline(lines, path);) {
            if (usable_font(path)) return path;
            if (!told) std::fprintf(stderr, "vakit: sistemin yazı tipi okunamadı, başkası aranıyor: %s\n", path.c_str());
            told = true;
        }
    }
#endif
    throw std::runtime_error("sistemde Türkçe harfleri olan, okunabilir bir yazı tipi yok. DejaVu Sans veya Noto Sans kurup yeniden açın.");
}

// Sistemin ekran ölçeği: 27 inçlik 4K'da çoğu kez 1,5. Arayüz birimi (dp) bu kadar pikseldir.
float screen_scale(GLFWwindow* window) {
    float x = 1, y = 1;
    glfwGetWindowContentScale(window, &x, &y);
    return std::clamp(x, 1.0f, 4.0f);
}

// Farenin pencere birimindeki yerini dp'ye çevirecek çarpan. macOS'ta pencere birimi zaten dp'dir, X11 ve Windows'ta piksel.
double mouse_scale(GLFWwindow* window) {
    int width, height, across, down;
    glfwGetWindowSize(window, &width, &height), glfwGetFramebufferSize(window, &across, &down);
    return width > 0 && across > 0 ? double(across) / width / screen_scale(window) : 1;
}

void move_mouse(GLFWwindow* window, double x, double y) {
    const double scale = mouse_scale(window);
    ImGui_ImplGlfw_CursorPosCallback(window, x * scale, y * scale);
}

// ImGui, fare dışarıdayken yerini pencereden kendi okur ve ölçeği bilmez. O yüzden çıkış ona bildirilmez, imleç
// buradan kaldırılır; düğme basılıyken dışarı taşan sürükleme sürer.
void cross_mouse(GLFWwindow* window, int entered) {
    if (entered) ImGui_ImplGlfw_CursorEnterCallback(window, entered);
    else if (!ImGui::IsAnyMouseDown()) ImGui::GetIO().AddMousePosEvent(-FLT_MAX, -FLT_MAX);
}

void start_imgui(GLFWwindow* window) {
    ImGui::CreateContext();
    ImGui_ImplGlfw_InitForOpenGL(window, true);
    glfwSetCursorPosCallback(window, move_mouse);
    glfwSetCursorEnterCallback(window, cross_mouse);
    cross_mouse(window, true), cross_mouse(window, false);
    if (glfwGetWindowAttrib(window, GLFW_HOVERED)) {
        double x, y;
        glfwGetCursorPos(window, &x, &y), move_mouse(window, x, y);
    }
    ImGui_ImplOpenGL3_Init("#version 130");
    ImGui::GetIO().IniFilename = nullptr;
}

void stop_imgui() {
    ImGui_ImplOpenGL3_Shutdown();
    ImGui_ImplGlfw_Shutdown();
    ImGui::DestroyContext();
}

void new_frame(GLFWwindow* window) {
    ImGui_ImplOpenGL3_NewFrame();
    ImGui_ImplGlfw_NewFrame();
    int width, height;
    glfwGetFramebufferSize(window, &width, &height);
    ImGuiIO& io = ImGui::GetIO();
    const float scale = screen_scale(window);
    io.DisplaySize = ImVec2(float(width) / scale, float(height) / scale), io.DisplayFramebufferScale = ImVec2(scale, scale);
    ImGui::NewFrame();
}

// ImGui'nin hazırladığı kareyi pencereye basar.
void present(GLFWwindow* window) {
    ImGui::Render();
    int width, height;
    glfwGetFramebufferSize(window, &width, &height);
    glViewport(0, 0, width, height);
    glClear(GL_COLOR_BUFFER_BIT);
    ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());
    glfwSwapBuffers(window);
}

// Uçbirimden açılmayan program sessizce kapanmasın: hata, pencere kapatılana dek görünür.
void show_error(GLFWwindow* window, std::string message) {
    std::fprintf(stderr, "vakit: %s\n", message.c_str());
    // Yazı tipi olmayabilir; ImGui'ninkinde bu harfler yoktur.
    for (const auto& [letter, plain] : {std::pair{"ı", "i"}, {"İ", "I"}, {"ğ", "g"}, {"Ğ", "G"}, {"ş", "s"}, {"Ş", "S"}}) {
        for (std::size_t at; (at = message.find(letter)) != std::string::npos;) message.replace(at, std::string_view(letter).size(), plain);
    }
    stop_imgui(), start_imgui(window);  // hata, karenin ortasında da çıkmış olabilir
    ImFontConfig config;
    config.SizePixels = 26;
    ImFont* const font = ImGui::GetIO().Fonts->AddFontDefault(&config);
    while (!glfwWindowShouldClose(window)) {
        new_frame(window);
        const ImVec2 size = ImGui::GetIO().DisplaySize;
        ImGui::GetBackgroundDrawList()->AddText(font, font->FontSize, ImVec2(40, size.y / 3), IM_COL32(236, 234, 228, 255), ("Vakit: " + message).c_str(), nullptr, size.x - 80);
        present(window);
        glfwWaitEventsTimeout(1);
    }
}

#ifdef __linux__
extern "C" void* glfwGetX11Display();  // glfw3native.h, X11 başlıklarını da isterdi
extern "C" unsigned long glfwGetX11Window(GLFWwindow* window);
#endif

// Pencere yöneticisi açılan pencereye klavyeyi vermesin (EWMH, _NET_WM_USER_TIME = 0); kullanıcı o sırada yazıyor olabilir.
void decline_focus([[maybe_unused]] GLFWwindow* window) {
#ifdef __linux__
    if (glfwGetPlatform() != GLFW_PLATFORM_X11) return;
    void* const x11 = dlopen("libX11.so.6", RTLD_LAZY);  // GLFW zaten yüklemiştir
    if (!x11) return;
    const auto atom = reinterpret_cast<unsigned long (*)(void*, const char*, int)>(dlsym(x11, "XInternAtom"));
    const auto change = reinterpret_cast<int (*)(void*, unsigned long, unsigned long, unsigned long, int, int, const unsigned char*, int)>(dlsym(x11, "XChangeProperty"));
    const unsigned long never = 0, cardinal = 6;
    if (atom && change) change(glfwGetX11Display(), glfwGetX11Window(window), atom(glfwGetX11Display(), "_NET_WM_USER_TIME", 0), cardinal, 32, 0, reinterpret_cast<const unsigned char*>(&never), 1);
#endif
}

// Bekçinin haberi, sistemde bildirim gösteren program yoksa: ekranın sağ üstünde, basılınca kapanan küçük pencere.
void show_notice(GLFWwindow* window, const char* title, const char* detail) {
    const std::string path = system_font();
    ImGuiIO& io = ImGui::GetIO();
    static const ImWchar letters[] = {0x20, 0x24F, 0x2010, 0x203A, 0};
    ImFontConfig config;
    config.RasterizerDensity = screen_scale(window);
    ImFont* const large = io.Fonts->AddFontFromFileTTF(path.c_str(), 21, &config, letters);
    ImFont* const small = io.Fonts->AddFontFromFileTTF(path.c_str(), 16, &config, letters);
    io.Fonts->Build();  // yazılar ilk kareden önce ölçülür
    const float width = std::max(large->CalcTextSizeA(21, 1e6f, 0, title).x, small->CalcTextSizeA(16, 1e6f, 0, detail).x) + 96, height = 78;
    const float pixels = screen_scale(window);
    glfwSetWindowSize(window, int(width * pixels), int(height * pixels));
    int left, top, across, down;
    glfwGetMonitorWorkarea(glfwGetPrimaryMonitor(), &left, &top, &across, &down);
    glfwSetWindowPos(window, left + across - int((width + 24) * pixels), top + int(24 * pixels));
    glfwSetInputMode(window, GLFW_STICKY_MOUSE_BUTTONS, GLFW_TRUE);  // iki bakış arasındaki basış kaçmasın
    decline_focus(window);
    glfwShowWindow(window);
    while (!glfwWindowShouldClose(window)) {
        new_frame(window);
        ImDrawList* const list = ImGui::GetBackgroundDrawList();
        const ImU32 gold = IM_COL32(214, 181, 122, 255);
        list->AddRectFilled(ImVec2(0, 0), io.DisplaySize, IM_COL32(19, 23, 31, 255));
        list->AddRect(ImVec2(0.5f, 0.5f), ImVec2(io.DisplaySize.x - 0.5f, io.DisplaySize.y - 0.5f), (gold & 0x00FFFFFF) | 110u << IM_COL32_A_SHIFT);
        draw_lale(list, ImVec2(38, 21), 28, gold, true);
        list->AddText(large, 21, ImVec2(70, 15), IM_COL32(236, 234, 228, 255), title);
        list->AddText(small, 16, ImVec2(70, 43), IM_COL32(146, 153, 166, 255), detail);
        present(window);
        glfwWaitEventsTimeout(60);
        if (glfwGetMouseButton(window, GLFW_MOUSE_BUTTON_LEFT) == GLFW_PRESS) return;
    }
}

void run(GLFWwindow* window) {
    Host host;
    host.file = map_file;
    host.font = system_font();
    host.settings = vakit::config_directory();
    host.density = screen_scale(window);
    host.large_type = true;
    host.gl = glfwGetProcAddress;
    Speaker speaker;
    host.play_sound = [&speaker, folder = host.settings](const std::string& name) {
        std::error_code error;
        const std::filesystem::path data = std::filesystem::read_symlink("/proc/self/exe", error).parent_path() / "data";
        if (name.empty()) speaker.stop();
        else speaker.play(data / vakit::sound_file(folder, name), vakit::kOnceSeconds, false);
    };
    host.sound_state = [&speaker] { return SoundState(speaker.state()); };
    host.alarms_changed = [folder = host.settings] { keep_watch(folder, true); };
    keep_watch(host.settings, false);
    App app(host);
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
        app.prepare();
        new_frame(window);
        app.frame();
        present(window);
    }
}

}  // namespace

// `./main 390x844` o boyutta sabit bir pencere açar; telefon yerleşimlerini denemek için.
int main(int count, char** arguments) {
    if (count > 1 && std::string_view(arguments[1]) == "--bekci") return watch_alarms(vakit::config_directory(), count > 2);
    if (count == 5 && std::string_view(arguments[1]) == "--cal") return play_file(arguments[2], std::atof(arguments[3]), std::string_view(arguments[4]) == "surekli");
    const bool notice = count == 4 && std::string_view(arguments[1]) == "--haber";
    int width = 1360, height = 860;
    const bool fixed = count > 1;
    if (fixed && !notice && (std::sscanf(arguments[1], "%dx%d", &width, &height) != 2 || width < 320 || height < 320)) {
        std::fprintf(stderr, "kullanım: %s [GENİŞLİKxYÜKSEKLİK], en az 320x320\n", arguments[0]);
        return 2;
    }
    // NVIDIA sürücüsü birkaç kareyi sıraya dizer, sürüklenen harita elin gerisinde kalır; bir kare yeter.
    setenv("__GL_MaxFramesAllowed", "1", 0);
    if (!glfwInit()) return 1;
    glfwWindowHint(GLFW_RESIZABLE, !fixed);
    glfwWindowHint(GLFW_SCALE_TO_MONITOR, GLFW_TRUE);  // verilen boyut dp'dir
    if (notice) {  // yazılanı bölmesin: klavye odağını almaz
        for (const int hint : {GLFW_VISIBLE, GLFW_DECORATED, GLFW_FOCUSED, GLFW_FOCUS_ON_SHOW}) glfwWindowHint(hint, GLFW_FALSE);
        glfwWindowHint(GLFW_FLOATING, GLFW_TRUE);
        width = 420, height = 78;
    }
    GLFWwindow* window = glfwCreateWindow(width, height, "Vakit", nullptr, nullptr);
    if (!window) return glfwTerminate(), 1;
    glfwMakeContextCurrent(window);
    const int least = int(std::ceil(320 / mouse_scale(window)));
    if (!fixed) glfwSetWindowSizeLimits(window, least, least, GLFW_DONT_CARE, GLFW_DONT_CARE);
    glfwSwapInterval(1);
    start_imgui(window);

    int status = 0;
    try {
        if (notice) show_notice(window, arguments[2], arguments[3]);
        else run(window);
    } catch (const std::exception& error) {
        show_error(window, error.what());
        status = 1;
    }

    stop_imgui();
    glfwDestroyWindow(window);
    glfwTerminate();
    return status;
}
