#include "test_host.h"

#include <as_context.h>
#include <scriptarray.h>
#include <scriptdictionary.h>
#include <scriptmath.h>
#include <scriptstdstring.h>
#include <weakref.h>

#include <atomic>
#include <cinttypes>
#include <cstdio>
#include <new>
#include <string>

namespace asjit::test {

namespace {

std::atomic<int32_t> g_trackedLive{0};

std::string Itos(int v) {
    char buf[32];
    std::snprintf(buf, sizeof(buf), "%d", v);
    return buf;
}

std::string Utos(asUINT v) {
    char buf[32];
    std::snprintf(buf, sizeof(buf), "%u", v);
    return buf;
}

std::string I64tos(asINT64 v) {
    char buf[48];
    std::snprintf(buf, sizeof(buf), "%" PRId64, static_cast<int64_t>(v));
    return buf;
}

std::string U64tos(asQWORD v) {
    char buf[48];
    std::snprintf(buf, sizeof(buf), "%" PRIu64, static_cast<uint64_t>(v));
    return buf;
}

std::string Ftos(float v) {
    char buf[64];
    std::snprintf(buf, sizeof(buf), "%.9g", static_cast<double>(v));
    return buf;
}

std::string Dtos(double v) {
    char buf[64];
    std::snprintf(buf, sizeof(buf), "%.17g", v);
    return buf;
}

int Add2(int a, int b) {
    return a + b;
}

asINT64 Add64(asINT64 a, asINT64 b) {
    return a + b;
}

float Mul2f(float a, float b) {
    return a * b;
}

double Mul2d(double a, double b) {
    return a * b;
}

void Accumulate(int& total, int v) {
    total += v;
}

void RaiseError() {
    if (asIScriptContext* ctx = asGetActiveContext()) {
        ctx->SetException("script error", true);
    }
}

void PoisonStack() {
    if (auto* ctx = static_cast<asCContext*>(asGetActiveContext())) {
        for (int offset = 1; offset <= 32; ++offset) {
            ctx->m_regs.stackPointer[-offset] = 1;
        }
    }
}

void RunGC() {
    if (asIScriptContext* ctx = asGetActiveContext()) {
        ctx->GetEngine()->GarbageCollect(asGC_FULL_CYCLE);
    }
}

// ---- Value types (pass-by-value & return-by-value ABI tests) ----
void Vec2iCtor(int32_t x, int32_t y, void* mem) {
    new (mem) Vec2i{x, y};
}
Vec2i Vec2iAdd(Vec2i a, Vec2i b) {
    return Vec2i{a.x + b.x, a.y + b.y};
}
int32_t Vec2iDot(Vec2i a, Vec2i b) {
    return a.x * b.x + a.y * b.y;
}

void Vec4fCtor(float x, float y, float z, float w, void* mem) {
    new (mem) Vec4f{x, y, z, w};
}
Vec4f Vec4fAdd(Vec4f a, Vec4f b) {
    return Vec4f{a.x + b.x, a.y + b.y, a.z + b.z, a.w + b.w};
}
float Vec4fDot(Vec4f a, Vec4f b) {
    return a.x * b.x + a.y * b.y + a.z * b.z + a.w * b.w;
}

void Mat2dCtor(double a, double b, double c, double d, void* mem) {
    new (mem) Mat2d{a, b, c, d};
}
Mat2d Mat2dMul(Mat2d a, Mat2d b) {
    return Mat2d{
        a.m00 * b.m00 + a.m01 * b.m10,
        a.m00 * b.m01 + a.m01 * b.m11,
        a.m10 * b.m00 + a.m11 * b.m10,
        a.m10 * b.m01 + a.m11 * b.m11,
    };
}
double Mat2dDet(Mat2d m) {
    return m.m00 * m.m11 - m.m01 * m.m10;
}

void TrackedBoxDefaultCtor(void* mem) {
    new (mem) TrackedBox();
}
void TrackedBoxValCtor(int32_t v, int32_t t, void* mem) {
    new (mem) TrackedBox(v, t);
}
void TrackedBoxCopyCtor(const TrackedBox& other, void* mem) {
    new (mem) TrackedBox(other);
}
void TrackedBoxDtor(TrackedBox* self) {
    self->~TrackedBox();
}
TrackedBox MakeTrackedBox(int32_t v, int32_t t) {
    return TrackedBox(v, t);
}
int32_t SumTrackedBoxes(const TrackedBox& a, const TrackedBox& b) {
    return a.value + b.value + a.tag + b.tag;
}

} // namespace

TrackedBox::TrackedBox() noexcept {
    g_trackedLive.fetch_add(1, std::memory_order_relaxed);
}
TrackedBox::TrackedBox(int32_t v, int32_t t) noexcept : value(v), tag(t) {
    g_trackedLive.fetch_add(1, std::memory_order_relaxed);
}
TrackedBox::TrackedBox(const TrackedBox& other) noexcept : value(other.value), tag(other.tag) {
    g_trackedLive.fetch_add(1, std::memory_order_relaxed);
}
TrackedBox& TrackedBox::operator=(const TrackedBox& other) noexcept {
    value = other.value;
    tag = other.tag;
    return *this;
}
TrackedBox::~TrackedBox() noexcept {
    g_trackedLive.fetch_sub(1, std::memory_order_relaxed);
}

void ResetTrackedBoxCounters() noexcept {
    g_trackedLive.store(0, std::memory_order_relaxed);
}

int32_t GetTrackedBoxLiveCount() noexcept {
    return g_trackedLive.load(std::memory_order_relaxed);
}

void MessageCallback(const asSMessageInfo* msg, void*) {
    if (msg && msg->type == asMSGTYPE_ERROR) {
        std::fprintf(stderr, "  [AS ERROR] %s (%d,%d): %s\n",
                     msg->section ? msg->section : "", msg->row, msg->col,
                     msg->message ? msg->message : "");
    }
}

bool RegisterStandardTestHost(asIScriptEngine* engine) {
    if (!engine) return false;
    RegisterStdString(engine);
    RegisterScriptArray(engine, true);
    RegisterScriptDictionary(engine);
    RegisterScriptMath(engine);
    RegisterScriptWeakRef(engine);

    auto ok = [](int r) { return r >= 0; };
    bool all = true;
    all &= ok(engine->RegisterGlobalFunction("string itos(int)", asFUNCTION(Itos), asCALL_CDECL));
    all &= ok(engine->RegisterGlobalFunction("string utos(uint)", asFUNCTION(Utos), asCALL_CDECL));
    all &= ok(engine->RegisterGlobalFunction("string i64tos(int64)", asFUNCTION(I64tos), asCALL_CDECL));
    all &= ok(engine->RegisterGlobalFunction("string u64tos(uint64)", asFUNCTION(U64tos), asCALL_CDECL));
    all &= ok(engine->RegisterGlobalFunction("string ftos(float)", asFUNCTION(Ftos), asCALL_CDECL));
    all &= ok(engine->RegisterGlobalFunction("string dtos(double)", asFUNCTION(Dtos), asCALL_CDECL));
    all &= ok(engine->RegisterGlobalFunction("int add2(int, int)", asFUNCTION(Add2), asCALL_CDECL));
    all &= ok(engine->RegisterGlobalFunction("int64 add64(int64, int64)", asFUNCTION(Add64), asCALL_CDECL));
    all &= ok(engine->RegisterGlobalFunction("float mul2f(float, float)", asFUNCTION(Mul2f), asCALL_CDECL));
    all &= ok(engine->RegisterGlobalFunction("double mul2d(double, double)", asFUNCTION(Mul2d), asCALL_CDECL));
    all &= ok(engine->RegisterGlobalFunction("void accumulate(int &out, int)", asFUNCTION(Accumulate), asCALL_CDECL));
    all &= ok(engine->RegisterGlobalFunction("void RaiseError()", asFUNCTION(RaiseError), asCALL_CDECL));
    all &= ok(engine->RegisterGlobalFunction("void PoisonStack()", asFUNCTION(PoisonStack), asCALL_CDECL));
    all &= ok(engine->RegisterGlobalFunction("void RunGC()", asFUNCTION(RunGC), asCALL_CDECL));

    // 8B POD Vec2i
    all &= ok(engine->RegisterObjectType("Vec2i", sizeof(Vec2i),
                                         asOBJ_VALUE | asOBJ_POD | asOBJ_APP_CLASS_ALLINTS | asGetTypeTraits<Vec2i>()));
    all &= ok(engine->RegisterObjectProperty("Vec2i", "int x", asOFFSET(Vec2i, x)));
    all &= ok(engine->RegisterObjectProperty("Vec2i", "int y", asOFFSET(Vec2i, y)));
    all &= ok(engine->RegisterObjectBehaviour("Vec2i", asBEHAVE_CONSTRUCT, "void f(int, int)",
                                              asFUNCTION(Vec2iCtor), asCALL_CDECL_OBJLAST));
    all &= ok(engine->RegisterGlobalFunction("Vec2i vec2i_add(Vec2i, Vec2i)", asFUNCTION(Vec2iAdd), asCALL_CDECL));
    all &= ok(engine->RegisterGlobalFunction("int vec2i_dot(Vec2i, Vec2i)", asFUNCTION(Vec2iDot), asCALL_CDECL));

    // 16B POD Vec4f
    all &= ok(engine->RegisterObjectType("Vec4f", sizeof(Vec4f),
                                         asOBJ_VALUE | asOBJ_POD | asOBJ_APP_CLASS_ALLFLOATS | asGetTypeTraits<Vec4f>()));
    all &= ok(engine->RegisterObjectProperty("Vec4f", "float x", asOFFSET(Vec4f, x)));
    all &= ok(engine->RegisterObjectProperty("Vec4f", "float y", asOFFSET(Vec4f, y)));
    all &= ok(engine->RegisterObjectProperty("Vec4f", "float z", asOFFSET(Vec4f, z)));
    all &= ok(engine->RegisterObjectProperty("Vec4f", "float w", asOFFSET(Vec4f, w)));
    all &= ok(engine->RegisterObjectBehaviour("Vec4f", asBEHAVE_CONSTRUCT, "void f(float, float, float, float)",
                                              asFUNCTION(Vec4fCtor), asCALL_CDECL_OBJLAST));
    all &= ok(engine->RegisterGlobalFunction("Vec4f vec4f_add(Vec4f, Vec4f)", asFUNCTION(Vec4fAdd), asCALL_CDECL));
    all &= ok(engine->RegisterGlobalFunction("float vec4f_dot(Vec4f, Vec4f)", asFUNCTION(Vec4fDot), asCALL_CDECL));

    // 32B POD Mat2d
    all &= ok(engine->RegisterObjectType("Mat2d", sizeof(Mat2d),
                                         asOBJ_VALUE | asOBJ_POD | asOBJ_APP_CLASS_ALLFLOATS |
                                         asOBJ_APP_CLASS_ALIGN8 | asGetTypeTraits<Mat2d>()));
    all &= ok(engine->RegisterObjectProperty("Mat2d", "double m00", asOFFSET(Mat2d, m00)));
    all &= ok(engine->RegisterObjectProperty("Mat2d", "double m01", asOFFSET(Mat2d, m01)));
    all &= ok(engine->RegisterObjectProperty("Mat2d", "double m10", asOFFSET(Mat2d, m10)));
    all &= ok(engine->RegisterObjectProperty("Mat2d", "double m11", asOFFSET(Mat2d, m11)));
    all &= ok(engine->RegisterObjectBehaviour("Mat2d", asBEHAVE_CONSTRUCT, "void f(double, double, double, double)",
                                              asFUNCTION(Mat2dCtor), asCALL_CDECL_OBJLAST));
    all &= ok(engine->RegisterGlobalFunction("Mat2d mat2d_mul(Mat2d, Mat2d)", asFUNCTION(Mat2dMul), asCALL_CDECL));
    all &= ok(engine->RegisterGlobalFunction("double mat2d_det(Mat2d)", asFUNCTION(Mat2dDet), asCALL_CDECL));

    // Non-POD TrackedBox
    all &= ok(engine->RegisterObjectType("TrackedBox", sizeof(TrackedBox),
                                         asOBJ_VALUE | asGetTypeTraits<TrackedBox>()));
    all &= ok(engine->RegisterObjectProperty("TrackedBox", "int value", asOFFSET(TrackedBox, value)));
    all &= ok(engine->RegisterObjectProperty("TrackedBox", "int tag", asOFFSET(TrackedBox, tag)));
    all &= ok(engine->RegisterObjectBehaviour("TrackedBox", asBEHAVE_CONSTRUCT, "void f()",
                                              asFUNCTION(TrackedBoxDefaultCtor), asCALL_CDECL_OBJLAST));
    all &= ok(engine->RegisterObjectBehaviour("TrackedBox", asBEHAVE_CONSTRUCT, "void f(int, int)",
                                              asFUNCTION(TrackedBoxValCtor), asCALL_CDECL_OBJLAST));
    all &= ok(engine->RegisterObjectBehaviour("TrackedBox", asBEHAVE_CONSTRUCT, "void f(const TrackedBox &in)",
                                              asFUNCTION(TrackedBoxCopyCtor), asCALL_CDECL_OBJLAST));
    all &= ok(engine->RegisterObjectBehaviour("TrackedBox", asBEHAVE_DESTRUCT, "void f()",
                                              asFUNCTION(TrackedBoxDtor), asCALL_CDECL_OBJLAST));
    all &= ok(engine->RegisterObjectMethod("TrackedBox", "TrackedBox &opAssign(const TrackedBox &in)",
                                           asMETHOD(TrackedBox, operator=), asCALL_THISCALL));
    all &= ok(engine->RegisterGlobalFunction("TrackedBox make_box(int, int)", asFUNCTION(MakeTrackedBox), asCALL_CDECL));
    all &= ok(engine->RegisterGlobalFunction("int sum_boxes(const TrackedBox &in, const TrackedBox &in)",
                                             asFUNCTION(SumTrackedBoxes), asCALL_CDECL));
    all &= ok(engine->RegisterGlobalFunction("int live_boxes()", asFUNCTION(GetTrackedBoxLiveCount), asCALL_CDECL));

    return all;
}

} // namespace asjit::test
