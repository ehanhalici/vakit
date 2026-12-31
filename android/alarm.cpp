// Alarmların hesabını (src/alarm.hpp) Java'ya verir. Uygulama açık olmadan da çağrılır.
#include <exception>
#include <string>

#include <android/log.h>
#include <jni.h>

#include "../src/alarm.hpp"
#include "asset.hpp"

using namespace vakit;

// `after`dan sonraki ilk alarm: {an, başlık, ayrıntı, ses dosyası, kapatana kadar çalıyorsa "1"}. Alarm kurulu değilse veya yer henüz seçilmediyse null.
extern "C" JNIEXPORT jobjectArray JNICALL Java_io_github_ehanhalici_vakit_Alarm_next(JNIEnv* env, jclass, jobject assets, jstring folder, jdouble after) {
    try {
        const std::string path = text_of(env, folder);
        const Alarms alarms = load_alarms(path);
        const auto place = load_place(path);
        if (!alarms.any() || !place) return nullptr;
        const ZoneList zones(read_asset(AAssetManager_fromJava(env, assets), "zones.tsv"));
        const auto ring = next_ring(*place, zones.find(place->zone), alarms, after);
        if (!ring) return nullptr;
        const jobjectArray result = env->NewObjectArray(5, env->FindClass("java/lang/String"), nullptr);
        const std::string texts[] = {std::to_string((long long)ring->time), ring->title, ring->detail, sound_file(path, ring->sound.name), ring->sound.endless ? "1" : "0"};
        for (jsize i = 0; i < 5; ++i) env->SetObjectArrayElement(result, i, env->NewStringUTF(texts[i].c_str()));
        return result;
    } catch (const std::exception& error) {
        __android_log_print(ANDROID_LOG_ERROR, "vakit", "alarm: %s", error.what());
        return nullptr;
    }
}
