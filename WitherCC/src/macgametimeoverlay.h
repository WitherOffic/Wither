#pragma once
#include <cstdint>

namespace MacGameTimeOverlay {
struct Surface;
Surface *create();
void destroy(Surface *surface);
void hide(Surface *surface);
void update(Surface *surface,std::int64_t pid,const char *label);
}
