// Widget'ın hesabını (src/widget.hpp) Java'ya verir. Uygulama açık olmadan da çağrılır.
#include <exception>
#include <iterator>
#include <string>

#include <android/asset_manager_jni.h>
#include <android/log.h>
#include <jni.h>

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

// Sayılar ve yazılar Widget.State'in okuduğu sıradadır. Yer henüz seçilmediyse null.
extern "C" JNIEXPORT jobjectArray JNICALL Java_io_github_ehanhalici_vakit_Widget_calculate(
    JNIEnv* env, jclass, jobject assets, jstring folder, jdouble time, jdoubleArray numbers) {
    try {
        const char* path = env->GetStringUTFChars(folder, nullptr);
        const auto place = load_place(path);
        env->ReleaseStringUTFChars(folder, path);
        if (!place) return nullptr;
        const ZoneList zones(read_asset(AAssetManager_fromJava(env, assets), "zones.tsv"));
        const WidgetState s = widget_state(*place, zones.find(place->zone), time);

        const jdouble values[] = {s.day_start, s.day_end, s.times[0], s.times[1], s.times[2], s.times[3], s.times[4], s.times[5], s.times[6],
                                  s.kerahats[0].from, s.kerahats[0].to, s.kerahats[1].from, s.kerahats[1].to, s.kerahats[2].from, s.kerahats[2].to,
                                  double(s.current), double(s.next), s.next_time, s.refresh, double(s.in_kerahat)};
        env->SetDoubleArrayRegion(numbers, 0, jsize(std::size(values)), values);
        const std::string* const texts[] = {&place->name, &s.hijri, &s.weekday, &s.kerahat, &s.next_clock, &s.clocks[0], &s.clocks[1],
                                            &s.clocks[2], &s.clocks[3], &s.clocks[4], &s.clocks[5]};
        const jobjectArray result = env->NewObjectArray(jsize(std::size(texts)), env->FindClass("java/lang/String"), nullptr);
        for (jsize i = 0; i < jsize(std::size(texts)); ++i) env->SetObjectArrayElement(result, i, env->NewStringUTF(texts[i]->c_str()));
        return result;
    } catch (const std::exception& error) {
        __android_log_print(ANDROID_LOG_ERROR, "vakit", "widget: %s", error.what());
        return nullptr;
    }
}
