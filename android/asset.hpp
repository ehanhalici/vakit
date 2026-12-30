// Java'dan çağrılan hesapların (widget.cpp, alarm.cpp) ortak parçaları
#pragma once

#include <string>

#include <android/asset_manager_jni.h>
#include <jni.h>

inline std::string read_asset(AAssetManager* assets, const char* name) {
    std::string content;
    if (AAsset* asset = AAssetManager_open(assets, name, AASSET_MODE_BUFFER)) {
        if (const void* data = AAsset_getBuffer(asset)) content.assign(static_cast<const char*>(data), std::size_t(AAsset_getLength64(asset)));
        AAsset_close(asset);
    }
    return content;
}

inline std::string text_of(JNIEnv* env, jstring value) {
    const char* const letters = env->GetStringUTFChars(value, nullptr);
    const std::string text = letters;
    env->ReleaseStringUTFChars(value, letters);
    return text;
}
