#include <cmath>
#include <cstdlib>
#include <ctime>
#include <optional>
#include <string>
#include "imgui/misc/single_file/imgui_single_file.h"
#include "imgui/backends/imgui_impl_glfw.h"
#include "imgui/backends/imgui_impl_opengl3.h"
#include "ImGuiDatePicker/ImGuiDatePicker.hpp"
#include <GLFW/glfw3.h>
#include "src/prayer.hpp"
#include "src/sun.hpp"

#define DEG_TO_RAD (M_PI / 180.0)

#define GET_YEAR(timePoint) int(timePoint.tm_year + 1900)
#define GET_MON(timePoint) int(timePoint.tm_mon + 1)

vakit::Location observer{38.72868, 34.38236, 1054};
char time_zone[64] = "Europe/Istanbul";  // IANA adı
char country[3] = "TR";
tm selected_tm;
int hour, minute;

vakit::SunPosition sun;
vakit::SunEvents events;
std::optional<vakit::PrayerTimes> prayers;
double sun_x, sun_y;

void set_time() {
    setenv("TZ", time_zone, 1);
    tzset();
    time_t now = time(nullptr);
    selected_tm = *localtime(&now);
    hour = selected_tm.tm_hour;
    minute = selected_tm.tm_min;
}

void calculate() {
    setenv("TZ", time_zone, 1);
    tzset();
    tm local = selected_tm;
    local.tm_sec = 0;
    local.tm_isdst = -1;  // yaz saatine mktime karar versin
    local.tm_hour = 12;
    local.tm_min = 0;
    mktime(&local);
    double utc_offset = local.tm_gmtoff;

    local.tm_hour = hour;
    local.tm_min = minute;
    local.tm_isdst = -1;
    time_t time = mktime(&local);

    vakit::Date date{GET_YEAR(selected_tm), GET_MON(selected_tm), selected_tm.tm_mday};
    vakit::Atmosphere atmosphere{vakit::standard_pressure(observer.elevation)};
    sun = vakit::sun_position(time, observer, atmosphere);
    events = vakit::sun_events(date, observer, utc_offset);
    prayers = vakit::PrayerCalendar(observer, country).times(date, utc_offset);

    // [-90, 90] -> [-1, 1]
    sun_y = sun.apparent_altitude / 90;
    sun_x = fmod(sun.azimuth + 90, 360);
}

void show_time(const char* name, double unix_time) {
    time_t time = time_t(std::floor(unix_time));
    tm local = *localtime(&time);
    ImGui::Text("%-7s %02d:%02d:%02d", name, local.tm_hour, local.tm_min, local.tm_sec);
}

void show_event(const char* name, const vakit::SunEvent& event) {
    if (event.status == vakit::EventStatus::Occurs) {
        show_time(name, event.time);
    } else {
        ImGui::Text("%-7s yok", name);
    }
}

void DrawSun(ImDrawList* draw_list, ImVec2 center, float radius) {
    // Açılardan x, y pozisyonu hesapla (basit kutupsal dönüşüm)
    // float angle = azm * (M_PI / 180.0f);  // Dereceyi radyana çevir
    // float height_factor = sin(alt * (M_PI / 180.0f)); // Yükseklik faktörü

    float x = center.x + radius * cos(sun_x * DEG_TO_RAD)  ;
    float y = center.y + (-1 * sun_y * radius) ; // Ekranda yukarı negatif y eksenidir
    // Güneş'i çember olarak çiz
    int sun_size = 7;
    draw_list->AddCircleFilled(ImVec2(x, y), sun_size, IM_COL32(255, 255, 0, 255));
    int line_long = 250;
    draw_list->AddLine(ImVec2(center.x-line_long, center.y), ImVec2(center.x+line_long, center.y), IM_COL32(0, 255, 0, 255), sun_size*1.8);
}

void render_ui() {
    ImGui::Begin("Günes Acisi Hesaplayici");

    ImGui::InputDouble("Enlem" , &observer.latitude, 0.1, 1,  "%.8f");
    ImGui::InputDouble("Boylam", &observer.longitude, 0.1, 1,  "%.8f");
    ImGui::InputDouble("Rakim", &observer.elevation, 10, 100,  "%.0f");
    ImGui::InputText("Saat dilimi", time_zone, sizeof time_zone);
    ImGui::InputText("Ulke", country, sizeof country, ImGuiInputTextFlags_CharsUppercase);
    ImGui::DatePicker("Date", selected_tm);

    // Saat ayarı
    ImGui::InputInt("Saat", &hour, 1, 1, ImGuiInputTextFlags_CharsDecimal);
    hour = (hour + 24) % 24;  // 0-23 sınırları içinde tut

    // Dakika ayarı (otomatik saat güncelleme)
    int prev_minute = minute;
    ImGui::InputInt("Dakika", &minute, 1, 5, ImGuiInputTextFlags_CharsDecimal);
    if (minute >= 60) {
        minute = 0;
        hour = (hour + 1) % 24;  // Dakika 60 olunca saat artar
    } else if (minute < 0) {
        minute = 59;
        hour = (hour - 1 + 24) % 24;  // Dakika -1 olunca saat azalır
    }
    
    observer.latitude = std::fmax(-90, std::fmin(90, observer.latitude));

    // Hesap her karede yinelenmesin, yalnızca girdi değişince yapılsın.
    char state[256];
    snprintf(state, sizeof state, "%.8f %.8f %.1f %s %s %d %d %d %d %d", observer.latitude,
             observer.longitude, observer.elevation, time_zone, country, selected_tm.tm_year,
             selected_tm.tm_mon, selected_tm.tm_mday, hour, minute);
    static std::string calculated;
    if (calculated != state) {
        calculate();
        calculated = state;
    }

    ImGui::Text("Yükseklik: %.2f° (kirilmasiz %.2f°)", sun.apparent_altitude, sun.altitude);
    ImGui::Text("Azimut:    %.2f°", sun.azimuth);
    ImGui::Separator();
    show_event("Dogus", events.sunrise);
    show_time("Zeval", events.transit);
    show_event("Batis", events.sunset);
    ImGui::Separator();
    if (prayers) {
        show_time("Imsak", prayers->imsak);
        show_time("Günes", prayers->gunes);
        show_time("Ögle", prayers->ogle);
        show_time("Ikindi", prayers->ikindi);
        show_time("Aksam", prayers->aksam);
        show_time("Yatsi", prayers->yatsi);
        if (prayers->estimated) ImGui::Text("Imsak ve yatsi takdiridir.");
    } else {
        ImGui::Text("Bu enlemde namaz vakti tanimli degil.");
    }

    ImGui::End();
}

int main() {
     if (!glfwInit()) return -1;
    set_time();
    
    GLFWwindow* window = glfwCreateWindow(800, 600, "Günes Acisi", NULL, NULL);
    glfwMakeContextCurrent(window);
    ImGui::CreateContext();
    ImGui_ImplGlfw_InitForOpenGL(window, true);
    ImGui_ImplOpenGL3_Init("#version 130");
  
    float scale_factor = 1.0f;  // 4K ekran için ölçek faktörü
    ImGui::GetStyle().ScaleAllSizes(scale_factor);

    ImGuiIO& io = ImGui::GetIO();
    float font_size = 28.0f;  // Font büyüklüğünü artır

    // Varsayılan fontları temizle ve yenisini yükle
    io.Fonts->Clear();
    io.Fonts->AddFontFromFileTTF("monospace.medium.ttf", font_size);

    io.Fonts->Build();




    while (!glfwWindowShouldClose(window)) {
        if (glfwGetKey(window, GLFW_KEY_Q) == GLFW_PRESS) {
            glfwSetWindowShouldClose(window, true);
        }
        glfwPollEvents();
        ImGui_ImplOpenGL3_NewFrame();
        ImGui_ImplGlfw_NewFrame();
        ImGui::NewFrame();
        
        render_ui();

        // Canvas
        ImGui::Begin("Günes Pozisyonu");
        ImVec2 canvas_p0 = ImGui::GetCursorScreenPos();
        ImVec2 canvas_size = ImGui::GetContentRegionAvail();
        ImVec2 center = ImVec2(canvas_p0.x + canvas_size.x * 0.5f, canvas_p0.y + canvas_size.y * 0.5f);
        ImDrawList* draw_list = ImGui::GetWindowDrawList();
        //draw_list->AddCircle(center, 200, IM_COL32(255, 255, 255, 255)); // Gökyüzü çemberi

        ImVec2 place_1 = ImVec2((canvas_p0.x + canvas_size.x * 0.5f) - 30, canvas_size.y * 0.5f);
        ImVec2 place_2 = ImVec2((canvas_p0.x + canvas_size.x * 0.5f) + 30, canvas_size.y * 0.5f);
        draw_list->AddLine(place_1, place_2, 3, 10.0f);
        DrawSun(draw_list, center, 200); // Güneş'i çiz
        ImGui::End();

        // Çizimleri uygula
        ImGui::Render();
        glViewport(0, 0, 800, 600);
        glClear(GL_COLOR_BUFFER_BIT);
        ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());
        glfwSwapBuffers(window);
        
    }
    
    ImGui_ImplOpenGL3_Shutdown();
    ImGui_ImplGlfw_Shutdown();
    ImGui::DestroyContext();
    glfwDestroyWindow(window);
    glfwTerminate();
    return 0;
}
