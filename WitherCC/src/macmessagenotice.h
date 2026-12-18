#pragma once
#include <cstddef>

namespace MacMessageNotice {
void requestPermission();
void post(bool english,bool sound);
bool playSample();
bool playNative(const char *wav,std::size_t size);
}
