// Android girişi: GameActivity ve OpenGL ES 3. Arayüz ui/ içindedir; burada pencere, dokunma,
// ekran klavyesi ve dosyalar ona bağlanır. Java tarafı yalnız çizim alanının kenarlarını belirler.
#include <algorithm>
#include <atomic>
#include <chrono>
#include <cfloat>
#include <cmath>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>

#include <EGL/egl.h>
#include <GLES3/gl3.h>
#include <android/asset_manager.h>
#include <android/log.h>
#include <game-activity/native_app_glue/android_native_app_glue.h>

#include "../src/settings.hpp"
#include "../ui/app.hpp"
#include "asset.hpp"
#include "imgui.h"
#include "imgui_impl_opengl3.h"

namespace {

void log_error(const char* what) { __android_log_print(ANDROID_LOG_ERROR, "vakit", "%s", what); }

double now() { return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count(); }

// data/ klasörü pakete kök olarak girer. .bin dosyaları pakette sıkıştırılmaz (build.gradle.kts): belleğe
// okunmaz, paketin kendisi eşlenir. Etkinlik aynı süreçte yeniden başlayabilir; dosyalar hep açık kalır.
std::string_view map_asset(AAssetManager* assets, const char* name) {
    static std::mutex mutex;
    static std::map<std::string, std::string_view> known;
    const std::lock_guard<std::mutex> lock(mutex);
    const std::string path = std::string(name).substr(std::string("data/").size());
    if (const auto found = known.find(path); found != known.end()) return found->second;
    AAsset* asset = AAssetManager_open(assets, path.c_str(), AASSET_MODE_BUFFER);
    const void* data = asset ? AAsset_getBuffer(asset) : nullptr;
    if (!data) throw std::runtime_error(path + " okunamadı");
    return known[path] = {static_cast<const char*>(data), std::size_t(AAsset_getLength64(asset))};
}

// Bağlam uygulama boyunca yaşar; arka plana gidince yalnız yüzey bırakılır.
class Screen {
public:
    Screen() {
        display_ = eglGetDisplay(EGL_DEFAULT_DISPLAY);
        eglInitialize(display_, nullptr, nullptr);
        const EGLint attributes[] = {EGL_RENDERABLE_TYPE, EGL_OPENGL_ES3_BIT, EGL_SURFACE_TYPE, EGL_WINDOW_BIT,
                                     EGL_RED_SIZE, 8, EGL_GREEN_SIZE, 8, EGL_BLUE_SIZE, 8, EGL_NONE};
        EGLint count = 0;
        if (!eglChooseConfig(display_, attributes, &config_, 1, &count) || count == 0) throw std::runtime_error("OpenGL ES 3 yok");
        create_context();
    }
    ~Screen() {
        detach();
        eglDestroyContext(display_, context_);
        eglTerminate(display_);
    }
    Screen(const Screen&) = delete;
    Screen& operator=(const Screen&) = delete;

    void attach(ANativeWindow* window) {
        detach();
        surface_ = eglCreateWindowSurface(display_, config_, window, nullptr);
        if (surface_ != EGL_NO_SURFACE) eglMakeCurrent(display_, surface_, surface_, context_);
    }
    void detach() {
        if (surface_ == EGL_NO_SURFACE) return;
        eglMakeCurrent(display_, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT);
        eglDestroySurface(display_, surface_);
        surface_ = EGL_NO_SURFACE;
    }
    bool visible() const { return surface_ != EGL_NO_SURFACE; }
    ImVec2 size() const {
        EGLint width = 0, height = 0;
        eglQuerySurface(display_, surface_, EGL_WIDTH, &width);
        eglQuerySurface(display_, surface_, EGL_HEIGHT, &height);
        return ImVec2(float(width), float(height));
    }
    // Bağlam kaybolduysa false; yenisi kurulmuştur, dokular yeniden yüklenmelidir.
    bool show() {
        if (eglSwapBuffers(display_, surface_) || eglGetError() != EGL_CONTEXT_LOST) return true;
        eglMakeCurrent(display_, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT);
        eglDestroyContext(display_, context_);
        create_context();
        eglMakeCurrent(display_, surface_, surface_, context_);
        return false;
    }

private:
    void create_context() {
        const EGLint attributes[] = {EGL_CONTEXT_CLIENT_VERSION, 3, EGL_NONE};
        context_ = eglCreateContext(display_, config_, EGL_NO_CONTEXT, attributes);
        if (context_ == EGL_NO_CONTEXT) throw std::runtime_error("OpenGL ES 3 bağlamı kurulamadı");
    }
    EGLDisplay display_ = EGL_NO_DISPLAY;
    EGLConfig config_ = nullptr;
    EGLContext context_ = EGL_NO_CONTEXT;
    EGLSurface surface_ = EGL_NO_SURFACE;
};

std::atomic<int> alarm_obstacle{0};  // Alarm.obstacle
std::atomic<int> sound_state{0};     // SoundState
std::mutex picked_mutex;
std::optional<PickedSound> picked_sound;  // MainActivity.soundPicked

class Program {
public:
    explicit Program(android_app* android) : android_(android) {
        density_ = std::max(1.0f, float(AConfiguration_getDensity(android->config)) / 160);
        ImGui::CreateContext();
        ImGuiIO& io = ImGui::GetIO();
        io.IniFilename = nullptr;
        io.BackendPlatformName = "vakit_android";
        io.MouseDoubleClickMaxDist = 24;  // parmak iki kez aynı noktaya değmez

        Host host;
        host.file = [assets = android->activity->assetManager](const char* name) { return map_asset(assets, name); };
        host.font = "/system/fonts/Roboto-Regular.ttf";
        host.settings = android->activity->internalDataPath;
        host.density = density_;
        host.map_width = 2160;  // telefonun ekranına yeter; boyaması ve belleği dörtte bir
        host.gl = eglGetProcAddress;
        android->activity->vm->AttachCurrentThread(&java_, nullptr);
        host.alarms_changed = [this, folder = host.settings] {
            call("alarmsChanged", "(Z)V", jboolean(vakit::load_alarms(folder).any()));
        };
        host.play_sound = [this, folder = host.settings](const std::string& name) {
            const jstring file = name.empty() ? nullptr : java_->NewStringUTF(vakit::sound_file(folder, name).c_str());
            call("playSound", "(Ljava/lang/String;)V", file);
            if (file) java_->DeleteLocalRef(file);
        };
        host.sound_state = [] { return SoundState(sound_state.load()); };
        host.list_sounds = [this] { call("listSounds", "()V"); };
        host.pick_sound = [this](const std::string& address) {
            const jstring text = java_->NewStringUTF(address.c_str());
            call("pickSound", "(Ljava/lang/String;)V", text);
            java_->DeleteLocalRef(text);
        };
        host.picked_sound = [] {
            const std::lock_guard<std::mutex> lock(picked_mutex);
            return std::exchange(picked_sound, std::nullopt);
        };
        host.alarm_warning = []() -> const char* {
            static const char* const texts[] = {nullptr, "bildirim izni kapalı", "alarm izni kapalı", "otomatik başlatma kapalı"};
            return texts[alarm_obstacle];
        };
        app_ = std::make_unique<App>(host);

        android->userData = this;
        android->onAppCmd = [](android_app* a, int32_t command) { static_cast<Program*>(a->userData)->on_command(command); };
        GameActivity_setImeEditorInfo(android->activity, GameTextInputType(TYPE_CLASS_TEXT | TYPE_TEXT_FLAG_CAP_WORDS),
                                      IME_ACTION_SEARCH, IME_FLAG_NO_FULLSCREEN);
    }
    ~Program() {
        app_.reset();
        if (renderer_) ImGui_ImplOpenGL3_Shutdown();
        ImGui::DestroyContext();
        android_->userData = nullptr;
        android_->onAppCmd = nullptr;
        android_->activity->vm->DetachCurrentThread();
    }

    void run() {
        while (!android_->destroyRequested) {
            // Görünmezken uygulama tümüyle durur.
            const double wait = screen_.visible() ? app_->wait() : -1;
            bool event = poll(wait);
            event = handle_input() || event;
            if (wait != 0) app_->woke(event);
            if (screen_.visible() && app_->prepare()) __android_log_print(ANDROID_LOG_INFO, "vakit", "hazır: %.2f s", now() - started_);
            if (screen_.visible() && !android_->destroyRequested) draw();
        }
    }

private:
    // MainActivity'nin değer dönmeyen işlevini çağırır.
    template <class... Values>
    void call(const char* name, const char* signature, Values... values) {
        const jobject activity = android_->activity->javaGameActivity;
        const jclass type = java_->GetObjectClass(activity);
        java_->CallVoidMethod(activity, java_->GetMethodID(type, name, signature), values...);
        if (java_->ExceptionCheck()) java_->ExceptionDescribe(), java_->ExceptionClear();
        java_->DeleteLocalRef(type);
    }

    // En çok `wait` saniye bekler (-1: süresiz); olay geldiyse true.
    bool poll(double wait) {
        bool event = false;
        int timeout = wait < 0 ? -1 : int(std::ceil(wait * 1000));
        for (;;) {
            android_poll_source* source = nullptr;
            const int result = ALooper_pollOnce(timeout, nullptr, nullptr, reinterpret_cast<void**>(&source));
            if (result < 0) return event;
            if (source) source->process(android_, source);
            if (android_->destroyRequested) return true;
            event = true, timeout = 0;
        }
    }

    void on_command(int32_t command) {
        switch (command) {
            case APP_CMD_INIT_WINDOW:
                screen_.attach(android_->window);
                if (!renderer_ && screen_.visible()) renderer_ = ImGui_ImplOpenGL3_Init("#version 300 es");
                last_frame_ = 0;
                break;
            case APP_CMD_TERM_WINDOW:
                if (screen_.visible()) app_->hide();
                screen_.detach();
                break;
            case APP_CMD_SOFTWARE_KB_VIS_CHANGED:
                // Kullanıcı klavyeyi kapattıysa arama kutusu da bırakılır.
                if (!android_->softwareKeyboardVisible && typing_ && now() - keyboard_time_ > 0.7) app_->stop_typing();
                break;
            case APP_CMD_EDITOR_ACTION:
                ImGui::GetIO().AddKeyEvent(ImGuiKey_Enter, true);
                ImGui::GetIO().AddKeyEvent(ImGuiKey_Enter, false);
                break;
            default:
                break;
        }
    }

    bool handle_input() {
        bool event = false;
        if (android_input_buffer* input = android_app_swap_input_buffers(android_)) {
            for (uint64_t i = 0; i < input->motionEventsCount; ++i) on_motion(input->motionEvents[i]);
            for (uint64_t i = 0; i < input->keyEventsCount; ++i) on_key(input->keyEvents[i]);
            event = input->motionEventsCount + input->keyEventsCount > 0;
            android_app_clear_motion_events(input);
            android_app_clear_key_events(input);
        }
        if (android_->textInputState) {
            android_->textInputState = 0;
            GameActivity_getTextInputState(android_->activity, [](void* self, const GameTextInputState* state) {
                static_cast<Program*>(self)->app_->set_search_text(std::string(state->text_UTF8, std::size_t(state->text_length)));
            }, this);
            event = true;
        }
        return event;
    }

    // Tek parmak faredir. İkinci parmak değince o tıklama iptal olur, harita iki parmağı izler.
    void on_motion(const GameActivityMotionEvent& event) {
        ImGuiIO& io = ImGui::GetIO();
        auto point = [&](uint32_t i) {
            return ImVec2(GameActivityPointerAxes_getX(&event.pointers[i]) / density_, GameActivityPointerAxes_getY(&event.pointers[i]) / density_);
        };
        const ImVec2 first = point(0);
        switch (event.action & AMOTION_EVENT_ACTION_MASK) {
            case AMOTION_EVENT_ACTION_DOWN:
                gesture_ = false;
                io.AddMouseSourceEvent(ImGuiMouseSource_TouchScreen);
                io.AddMousePosEvent(first.x, first.y);
                io.AddMouseButtonEvent(0, true);
                break;
            case AMOTION_EVENT_ACTION_POINTER_DOWN:
                if (!gesture_) cancel_touch();
                gesture_ = true, tracking_ = false;
                break;
            case AMOTION_EVENT_ACTION_POINTER_UP:
                tracking_ = false;
                break;
            case AMOTION_EVENT_ACTION_MOVE:
                if (!gesture_) {
                    io.AddMousePosEvent(first.x, first.y);
                } else if (event.pointerCount >= 2) {
                    const ImVec2 second = point(1), center((first.x + second.x) / 2, (first.y + second.y) / 2);
                    const float distance = std::max(20.0f, std::hypot(first.x - second.x, first.y - second.y));
                    if (tracking_) app_->pinch(center.x, center.y, distance / distance_, center.x - center_.x, center.y - center_.y);
                    center_ = center, distance_ = distance, tracking_ = true;
                }
                break;
            case AMOTION_EVENT_ACTION_UP:
                if (!gesture_) {
                    io.AddMousePosEvent(first.x, first.y);
                    io.AddMouseButtonEvent(0, false);
                }
                break;
            case AMOTION_EVENT_ACTION_CANCEL:
                if (!gesture_) cancel_touch();
                break;
            default:
                break;
        }
    }

    void cancel_touch() {
        ImGui::GetIO().AddMousePosEvent(-FLT_MAX, -FLT_MAX);
        ImGui::GetIO().AddMouseButtonEvent(0, false);
    }

    void on_key(const GameActivityKeyEvent& event) {
        const bool down = event.action == AKEY_EVENT_ACTION_DOWN;
        if (event.keyCode == AKEYCODE_BACK) {
            if (!down && !app_->back()) GameActivity_finish(android_->activity);
        } else if (event.keyCode == AKEYCODE_ENTER) {
            ImGui::GetIO().AddKeyEvent(ImGuiKey_Enter, down);
        }
    }

    // Arama kutusu etkinken ekran klavyesi açık durur.
    void update_keyboard() {
        const bool wanted = ImGui::GetIO().WantTextInput;
        if (wanted == typing_) return;
        typing_ = wanted, keyboard_time_ = now();
        if (wanted) {
            const std::string text = app_->search_text();
            const int32_t length = int32_t(text.size());
            const GameTextInputState state{text.c_str(), length, {length, length}, {-1, -1}};
            GameActivity_setTextInputState(android_->activity, &state);
            GameActivity_showSoftInput(android_->activity, 0);
        } else {
            GameActivity_hideSoftInput(android_->activity, 0);
        }
    }

    void draw() {
        ImGuiIO& io = ImGui::GetIO();
        const ImVec2 pixels = screen_.size();
        if (pixels.x < 1 || pixels.y < 1) return;
        io.DisplaySize = ImVec2(pixels.x / density_, pixels.y / density_);
        io.DisplayFramebufferScale = ImVec2(density_, density_);
        const double time = now();
        io.DeltaTime = last_frame_ > 0 ? std::max(1e-4f, float(time - last_frame_)) : 1 / 60.0f;
        last_frame_ = time;

        ImGui_ImplOpenGL3_NewFrame();
        ImGui::NewFrame();
        app_->frame();
        ImGui::Render();
        update_keyboard();
        glViewport(0, 0, int(pixels.x), int(pixels.y));
        glClearColor(11 / 255.0f, 14 / 255.0f, 20 / 255.0f, 1);
        glClear(GL_COLOR_BUFFER_BIT);
        ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());
        if (!screen_.show()) {
            ImGui_ImplOpenGL3_Shutdown();
            ImGui_ImplOpenGL3_Init("#version 300 es");
            app_->lose_graphics(), started_ = now();
        }
    }

    android_app* android_;
    JNIEnv* java_ = nullptr;
    Screen screen_;
    std::unique_ptr<App> app_;
    float density_ = 1;
    bool renderer_ = false;
    double started_ = now(), last_frame_ = 0;
    // Dokunma
    bool gesture_ = false, tracking_ = false;
    ImVec2 center_;
    float distance_ = 1;
    // Klavye
    bool typing_ = false;
    double keyboard_time_ = 0;
};

}  // namespace

extern "C" JNIEXPORT void JNICALL Java_io_github_ehanhalici_vakit_MainActivity_setAlarmObstacle(JNIEnv*, jclass, jint obstacle) {
    alarm_obstacle = obstacle >= 0 && obstacle <= 3 ? obstacle : 0;
}

extern "C" JNIEXPORT void JNICALL Java_io_github_ehanhalici_vakit_MainActivity_setSoundState(JNIEnv*, jclass, jint state) {
    sound_state = state >= 0 && state <= 2 ? state : 0;
}

extern "C" JNIEXPORT void JNICALL Java_io_github_ehanhalici_vakit_MainActivity_soundPicked(JNIEnv* env, jclass, jstring file, jstring title, jstring error) {
    const std::lock_guard<std::mutex> lock(picked_mutex);
    picked_sound = PickedSound{text_of(env, file), text_of(env, title), text_of(env, error), {}};
}

extern "C" JNIEXPORT void JNICALL Java_io_github_ehanhalici_vakit_MainActivity_soundsListed(JNIEnv* env, jclass, jobjectArray titles, jobjectArray addresses) {
    std::vector<ListedSound> list;
    for (jsize i = 0, count = env->GetArrayLength(titles); i < count; ++i) {
        const jstring title = jstring(env->GetObjectArrayElement(titles, i)), address = jstring(env->GetObjectArrayElement(addresses, i));
        list.push_back({text_of(env, title), text_of(env, address)});
        env->DeleteLocalRef(title), env->DeleteLocalRef(address);
    }
    const std::lock_guard<std::mutex> lock(picked_mutex);
    picked_sound = PickedSound{{}, "", "", std::move(list)};
}

void android_main(android_app* android) {
    try {
        Program(android).run();
    } catch (const std::exception& error) {
        log_error(error.what());
        GameActivity_finish(android->activity);
        while (!android->destroyRequested) {  // etkinlik kapanana dek olayları tüket
            android_poll_source* source = nullptr;
            if (ALooper_pollOnce(-1, nullptr, nullptr, reinterpret_cast<void**>(&source)) >= 0 && source) source->process(android, source);
        }
    }
}
