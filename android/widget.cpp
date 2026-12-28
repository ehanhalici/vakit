// Widget'ın ve akıllı saatin hesabını (src/widget.hpp) Java'ya verir. Uygulama açık olmadan da çağrılır.
#include <exception>
#include <string>
#include <vector>

#include <android/asset_manager_jni.h>
#include <android/log.h>
#include <jni.h>

#include "../src/sun.hpp"
#include "../src/widget.hpp"

using namespace vakit;

namespace {

std::string read_asset(AAssetManager* assets, const char* name) {
    std::string content;
    if (AAsset* asset = AAssetManager_open(assets, name, AASSET_MODE_BUFFER)) {
        if (const void* data = AAsset_getBuffer(asset)) content.assign(static_cast<const char*>(data), std::size_t(AAsset_getLength64(asset)));
        AAsset_close(asset);
    }
    return content;
}

}  // namespace

// Art arda durumların sayıları ve yazıları, State'in okuduğu sırada: {double[], String[]}. Yer henüz seçilmediyse null.
extern "C" JNIEXPORT jobjectArray JNICALL Java_io_github_ehanhalici_vakit_State_calculate(
    JNIEnv* env, jclass, jobject assets, jstring folder, jdouble from, jdouble to) {
    try {
        const char* path = env->GetStringUTFChars(folder, nullptr);
        const auto place = load_place(path);
        env->ReleaseStringUTFChars(folder, path);
        if (!place) return nullptr;
        const ZoneList zones(read_asset(AAssetManager_fromJava(env, assets), "zones.tsv"));
        std::vector<jdouble> numbers;
        std::vector<const std::string*> texts;
        const auto states = widget_states(*place, zones.find(place->zone), from, to);
        for (const auto& [time, s] : states) {
            numbers.insert(numbers.end(), {time, s.refresh, s.day_start, s.day_end, s.next_time, double(s.current), double(s.next), double(s.in_kerahat)});
            numbers.insert(numbers.end(), s.times.begin(), s.times.end());
            for (const Kerahat& k : s.kerahats) numbers.insert(numbers.end(), {k.from, k.to});
            texts.insert(texts.end(), {&place->name, &s.hijri, &s.weekday, &s.kerahat, &s.next_clock});
            for (const std::string& clock : s.clocks) texts.push_back(&clock);
        }
        const jdoubleArray values = env->NewDoubleArray(jsize(numbers.size()));
        env->SetDoubleArrayRegion(values, 0, jsize(numbers.size()), numbers.data());
        const jobjectArray words = env->NewObjectArray(jsize(texts.size()), env->FindClass("java/lang/String"), nullptr);
        for (jsize i = 0; i < jsize(texts.size()); ++i) {
            const jstring word = env->NewStringUTF(texts[std::size_t(i)]->c_str());
            env->SetObjectArrayElement(words, i, word);
            env->DeleteLocalRef(word);
        }
        const jobjectArray result = env->NewObjectArray(2, env->FindClass("java/lang/Object"), nullptr);
        env->SetObjectArrayElement(result, 0, values);
        env->SetObjectArrayElement(result, 1, words);
        return result;
    } catch (const std::exception& error) {
        __android_log_print(ANDROID_LOG_ERROR, "vakit", "widget: %s", error.what());
        return nullptr;
    }
}

// Güneşin [from, to] aralığında eşit aralıklı `count` andaki yüksekliği, derece.
extern "C" JNIEXPORT jdoubleArray JNICALL Java_io_github_ehanhalici_vakit_State_altitudes(
    JNIEnv* env, jclass, jstring folder, jdouble from, jdouble to, jint count) {
    const char* path = env->GetStringUTFChars(folder, nullptr);
    const auto place = load_place(path);
    env->ReleaseStringUTFChars(folder, path);
    std::vector<jdouble> values(std::size_t(count), 0);
    for (jint i = 0; place && i < count; ++i) values[std::size_t(i)] = sun_position(from + (to - from) * i / (count - 1), place->location).altitude;
    const jdoubleArray result = env->NewDoubleArray(count);
    env->SetDoubleArrayRegion(result, 0, count, values.data());
    return result;
}
