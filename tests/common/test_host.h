#pragma once

#include <angelscript.h>

#include <cstdint>

namespace asjit::test {

struct Vec2i {
    int32_t x;
    int32_t y;
};

struct Vec4f {
    float x;
    float y;
    float z;
    float w;
};

struct Mat2d {
    double m00;
    double m01;
    double m10;
    double m11;
};

struct TrackedBox {
    int32_t value = 0;
    int32_t tag   = 0;

    TrackedBox() noexcept;
    TrackedBox(int32_t v, int32_t t) noexcept;
    TrackedBox(const TrackedBox& other) noexcept;
    TrackedBox& operator=(const TrackedBox& other) noexcept;
    ~TrackedBox() noexcept;
};

void    ResetTrackedBoxCounters() noexcept;
int32_t GetTrackedBoxLiveCount() noexcept;
void    ResetHostObjectCounters() noexcept;
int32_t GetHostObjectLiveCount() noexcept;

void MessageCallback(const asSMessageInfo* msg, void* param);
bool RegisterStandardTestHost(asIScriptEngine* engine);

} // namespace asjit::test
