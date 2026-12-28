// Saatte yer araması ve ayarlar. Yer listesi belleğe okunmaz, paketin içinden eşlenir.
#include <memory>
#include <string>
#include <vector>

#include <android/asset_manager_jni.h>
#include <jni.h>

#include "../../src/places.hpp"
#include "../../src/settings.hpp"

using namespace vakit;

namespace {

std::string text_of(JNIEnv* env, jstring value) {
    const char* const chars = env->GetStringUTFChars(value, nullptr);
    std::string text(chars);
    env->ReleaseStringUTFChars(value, chars);
    return text;
}

std::unique_ptr<Places> places;  // yalnız ekranın iş parçacığı kullanır
std::vector<Place> found;

}  // namespace

// Sonuçlar: ad ve bölge art arda.
extern "C" JNIEXPORT jobjectArray JNICALL Java_io_github_ehanhalici_vakit_MainActivity_search(
    JNIEnv* env, jclass, jobject assets, jbyteArray query, jint limit) {
    if (!places) {
        AAsset* const asset = AAssetManager_open(AAssetManager_fromJava(env, assets), "places.bin", AASSET_MODE_BUFFER);  // hiç kapanmaz
        places = std::make_unique<Places>(std::string_view(static_cast<const char*>(AAsset_getBuffer(asset)), std::size_t(AAsset_getLength64(asset))));
    }
    std::string text(std::size_t(env->GetArrayLength(query)), 0);
    env->GetByteArrayRegion(query, 0, jsize(text.size()), reinterpret_cast<jbyte*>(text.data()));
    found = places->search(text, std::size_t(limit));
    const jobjectArray result = env->NewObjectArray(jsize(found.size() * 2), env->FindClass("java/lang/String"), nullptr);
    for (jsize i = 0; i < jsize(found.size()); ++i) {
        const Place& place = found[std::size_t(i)];
        std::string detail(place.region == place.name ? "" : place.region);
        if (!detail.empty()) detail += ", ";
        detail += places->country_name(place.country);
        const jstring name = env->NewStringUTF(std::string(place.name).c_str()), region = env->NewStringUTF(detail.c_str());
        env->SetObjectArrayElement(result, i * 2, name), env->SetObjectArrayElement(result, i * 2 + 1, region);
        env->DeleteLocalRef(name), env->DeleteLocalRef(region);
    }
    return result;
}

// Son aramanın `index` numaralı sonucu; hesap ayarları olduğu gibi kalır.
extern "C" JNIEXPORT void JNICALL Java_io_github_ehanhalici_vakit_MainActivity_choose(JNIEnv* env, jclass, jstring folder, jint index) {
    const std::string path = text_of(env, folder);
    const Place& place = found.at(std::size_t(index));
    const auto old = load_place(path);
    save_place(path, {std::string(place.name), std::string(place.country), std::string(place.zone), place.location, old ? old->method : kUsualMethod});
}

// Hesap ayarları {ikindi, yüksek enlem}; Asr ve HighLatitude sırasıyla.
extern "C" JNIEXPORT jintArray JNICALL Java_io_github_ehanhalici_vakit_MainActivity_method(JNIEnv* env, jclass, jstring folder) {
    const auto place = load_place(text_of(env, folder));
    const Method method = place ? place->method : kUsualMethod;
    const jint values[] = {jint(method.asr), jint(method.high_latitude)};
    const jintArray result = env->NewIntArray(2);
    env->SetIntArrayRegion(result, 0, 2, values);
    return result;
}

extern "C" JNIEXPORT void JNICALL Java_io_github_ehanhalici_vakit_MainActivity_setMethod(JNIEnv* env, jclass, jstring folder, jint asr, jint high_latitude) {
    const std::string path = text_of(env, folder);
    auto place = load_place(path);
    if (!place) return;
    place->method = {Asr(asr), HighLatitude(high_latitude)};
    save_place(path, *place);
}
