#include "test_host.h"

#include <as_context.h>
#include <scriptany.h>
#include <scriptarray.h>
#include <scriptdictionary.h>
#include <scriptgrid.h>
#include <scripthandle.h>
#include <scriptmath.h>
#include <scriptstdstring.h>
#include <weakref.h>

#include <atomic>
#include <cinttypes>
#include <cstdio>
#include <new>
#include <stdexcept>
#include <string>

namespace asjit::test {

namespace {

std::atomic<int32_t> g_trackedLive{0};
std::atomic<int32_t> g_hostObjLive{0};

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

int Mul2i(int a, int b) {
    return a * b;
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

void RunGCStep() {
    if (asIScriptContext* ctx = asGetActiveContext()) {
        ctx->GetEngine()->GarbageCollect(asGC_ONE_STEP);
    }
}

// ---- FastSysCall specializations + C++ std::exception throwers ----
int HostI32_0() {
    return 42;
}
int HostI32_0Throw() {
    throw std::runtime_error("cpp-exc-i32-0");
}
int HostI32_1(int x) {
    if (x < 0) throw std::runtime_error("cpp-exc-i32-1");
    return x * 3 + 1;
}
int HostI32_2Throw(int a, int b) {
    if (b == 0) throw std::runtime_error("cpp-exc-i32-2");
    return a / b;
}
int HostI32_3(int a, int b, int c) {
    if (c < 0) throw std::runtime_error("cpp-exc-i32-3");
    return a * 100 + b * 10 + c;
}
int HostI32_4(int a, int b, int c, int d) {
    return a + b * 2 + c * 3 + d * 4;
}
int g_voidSink = 0;
void HostVoid2(int a, int b) {
    if (a < 0) throw std::runtime_error("cpp-exc-void-2");
    g_voidSink = a + b;
}
int HostGetVoidSink() {
    return g_voidSink;
}
asINT64 HostI64_1(asINT64 x) {
    if (x == -999) throw std::runtime_error("cpp-exc-i64-1");
    return x * 2 + 5;
}
asINT64 HostI64_2Throw(asINT64 a, asINT64 b) {
    if (b == 0) throw std::runtime_error("cpp-exc-i64-2");
    return a - b;
}
float HostF32_1(float x) {
    if (x < -100.0f) throw std::runtime_error("cpp-exc-f32-1");
    return x * 2.0f + 0.5f;
}
double HostF64_1(double x) {
    if (x < -100.0) throw std::runtime_error("cpp-exc-f64-1");
    return x * 0.5 + 1.25;
}

// Generic calling convention
void HostGenericSum(asIScriptGeneric* gen) {
    const int a = static_cast<int>(gen->GetArgDWord(0));
    const int b = static_cast<int>(gen->GetArgDWord(1));
    const int c = static_cast<int>(gen->GetArgDWord(2));
    if (c == -999) throw std::runtime_error("cpp-exc-generic");
    gen->SetReturnDWord(static_cast<asDWORD>(a + b + c));
}

// Stdcall (on Win32) / cdecl elsewhere
#if defined(_WIN32) && !defined(_WIN64)
int __stdcall HostStdCallAdd(int a, int b) {
    return a + b * 3;
}
constexpr asDWORD kStdCallConv = asCALL_STDCALL;
#else
int HostStdCallAdd(int a, int b) {
    return a + b * 3;
}
constexpr asDWORD kStdCallConv = asCALL_CDECL;
#endif

// THISCALL_ASGLOBAL auxiliary object
struct GlobalService {
    int bias = 7;
    int Compute(int x) const { return x * 5 + bias; }
};
GlobalService g_globalService{};

// Reentrant script->C++->same-context-script execution via PushState/PopState
int ReenterCallback(int x) {
    asIScriptContext* ctx = asGetActiveContext();
    if (!ctx) return -1;
    asIScriptFunction* cur = ctx->GetFunction(0);
    if (!cur) return -2;
    asIScriptModule* mod = cur->GetModule();
    if (!mod) return -3;
    asIScriptFunction* target = mod->GetFunctionByName("reentrant_target");
    if (!target) return -4;

    if (ctx->PushState() < 0) return -5;
    int ret = -6;
    if (ctx->Prepare(target) >= 0) {
        ctx->SetArgDWord(0, static_cast<asDWORD>(x));
        if (ctx->Execute() == asEXECUTION_FINISHED) {
            ret = static_cast<int>(ctx->GetReturnDWord());
        }
    }
    ctx->PopState();
    return ret;
}

// AS 2.38+ Variadic generic functions
void HostVarSum(asIScriptGeneric* gen) {
    int sum = 0;
    const int n = gen->GetArgCount();
    for (int i = 0; i < n; ++i) {
        sum += static_cast<int>(gen->GetArgDWord(static_cast<asUINT>(i)));
    }
    gen->SetReturnDWord(static_cast<asDWORD>(sum));
}

void HostVarJoin(asIScriptGeneric* gen) {
    const auto* sep = static_cast<const std::string*>(gen->GetArgObject(0));
    std::string out;
    const int n = gen->GetArgCount();
    asIScriptEngine* eng = gen->GetEngine();
    const int strTypeId = eng->GetTypeIdByDecl("string");
    for (int i = 1; i < n; ++i) {
        if (i > 1 && sep) out += *sep;
        const int tid = gen->GetArgTypeId(static_cast<asUINT>(i));
        const void* ptr = gen->GetArgAddress(static_cast<asUINT>(i));
        if (!ptr) {
            out += "null";
        } else if (tid == asTYPEID_INT32) {
            out += Itos(*static_cast<const int*>(ptr));
        } else if (tid == asTYPEID_DOUBLE) {
            out += Dtos(*static_cast<const double*>(ptr));
        } else if (tid == asTYPEID_FLOAT) {
            out += Ftos(*static_cast<const float*>(ptr));
        } else if (tid == asTYPEID_BOOL) {
            out += (*static_cast<const bool*>(ptr)) ? "true" : "false";
        } else if (tid == strTypeId) {
            out += *static_cast<const std::string*>(ptr);
        } else {
            out += "?";
        }
    }
    gen->SetReturnObject(&out);
}

// AS 2.38+ Template generic functions
void HostTmplPick(asIScriptGeneric* gen) {
    const int tid = gen->GetArgTypeId(0);
    const bool takeFirst = gen->GetArgByte(2) != 0;
    const asUINT pickIdx = takeFirst ? 0u : 1u;
    if (tid == asTYPEID_INT32) {
        gen->SetReturnDWord(gen->GetArgDWord(pickIdx));
    } else if (tid == asTYPEID_DOUBLE) {
        gen->SetReturnDouble(gen->GetArgDouble(pickIdx));
    } else if (tid == gen->GetEngine()->GetTypeIdByDecl("string")) {
        gen->SetReturnObject(gen->GetAddressOfArg(pickIdx));
    } else {
        gen->SetReturnDWord(0);
    }
}

void HostTmplTypeSize(asIScriptGeneric* gen) {
    asIScriptFunction* fn = gen->GetFunction();
    const int subTid = fn ? fn->GetSubTypeId(0) : 0;
    const int sz = gen->GetEngine()->GetSizeOfPrimitiveType(subTid);
    if (sz > 0) {
        gen->SetReturnDWord(static_cast<asDWORD>(sz));
    } else if (const asITypeInfo* ti = gen->GetEngine()->GetTypeInfoById(subTid)) {
        gen->SetReturnDWord(ti->GetSize());
    } else {
        gen->SetReturnDWord(0);
    }
}

// ---- Host object types covering Thiscall1 (THISCALL / OBJFIRST / OBJLAST / virtual) + SCOPED / NOCOUNT / NOHANDLE ----
struct HostBuf {
    int refCount = 1;
    int data[4] = {10, 20, 30, 40};

    HostBuf() { g_hostObjLive.fetch_add(1, std::memory_order_relaxed); }
    virtual ~HostBuf() { g_hostObjLive.fetch_sub(1, std::memory_order_relaxed); }

    void AddRef() { ++refCount; }
    void Release() {
        if (--refCount == 0) delete this;
    }

    int* AtMember(int idx) {
        if (idx < 0) throw std::out_of_range("hostbuf-neg");
        if (idx >= 4) {
            if (asIScriptContext* ctx = asGetActiveContext()) {
                ctx->SetException("hostbuf-oob", true);
            }
            return nullptr;
        }
        return &data[idx];
    }

    virtual int* AtVirt(int idx) {
        if (idx < 0 || idx >= 4) throw std::out_of_range("hostbuf-virt-oob");
        return &data[idx];
    }
};

HostBuf* HostBufFactory() {
    return new HostBuf();
}

int* HostBufAtObjFirst(HostBuf* self, int idx) {
    if (idx < 0 || idx >= 4) throw std::out_of_range("hostbuf-first-oob");
    return &self->data[idx];
}

int* HostBufAtObjLast(int idx, HostBuf* self) {
    if (idx < 0 || idx >= 4) throw std::out_of_range("hostbuf-last-oob");
    return &self->data[idx];
}

struct HostBufAux {
    int mul = 10;
    int First(HostBuf* self, int idx) const {
        return (idx >= 0 && idx < 4) ? self->data[idx] * mul : -1;
    }
    int Last(int idx, HostBuf* self) const {
        return (idx >= 0 && idx < 4) ? self->data[idx] + mul : -2;
    }
};
HostBufAux g_hostBufAux{};

// asOBJ_REF | asOBJ_SCOPED
struct ScopedToken {
    int code = 0;
    explicit ScopedToken(int c) : code(c) { g_hostObjLive.fetch_add(1, std::memory_order_relaxed); }
    ~ScopedToken() { g_hostObjLive.fetch_sub(1, std::memory_order_relaxed); }
    int Read() const { return code * 2; }
};
ScopedToken* ScopedTokenFactory(int c) { return new ScopedToken(c); }
void ScopedTokenRelease(ScopedToken* self) { delete self; }

// asOBJ_REF | asOBJ_NOCOUNT
struct NoCountBox {
    int val = 0;
    void Set(int v) { val = v; }
    int Get() const { return val; }
};
NoCountBox g_noCountBox{};
NoCountBox* GetNoCountBox() { return &g_noCountBox; }

// asOBJ_REF | asOBJ_NOHANDLE
struct NoHandleState {
    int acc = 0;
    void Reset(int v) { acc = v; }
    int Add(int d) { acc += d; return acc; }
};
NoHandleState g_hostState{};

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
Mat2d Mat2dMul(const Mat2d& a, const Mat2d& b) {
    return Mat2d{
        a.m00 * b.m00 + a.m01 * b.m10,
        a.m00 * b.m01 + a.m01 * b.m11,
        a.m10 * b.m00 + a.m11 * b.m10,
        a.m10 * b.m01 + a.m11 * b.m11,
    };
}
#if defined(_MSC_VER) && defined(_M_ARM64)
// Upstream AngelScript as_callfunc_arm64.cpp assumes all hostReturnInMemory returns
// on Windows ARM64 are non-aggregate (passing retPointer in x0 instead of HFA d0-d3 / x8).
void Mat2dMulGeneric(asIScriptGeneric* gen) {
    const auto* a = static_cast<const Mat2d*>(gen->GetArgAddress(0));
    const auto* b = static_cast<const Mat2d*>(gen->GetArgAddress(1));
    const Mat2d res = Mat2dMul(*a, *b);
    gen->SetReturnObject(const_cast<Mat2d*>(&res));
}
#endif
double Mat2dDet(const Mat2d& m) {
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

void ResetHostObjectCounters() noexcept {
    g_hostObjLive.store(0, std::memory_order_relaxed);
    g_voidSink = 0;
    g_noCountBox.val = 0;
    g_hostState.acc = 0;
}

int32_t GetHostObjectLiveCount() noexcept {
    return g_hostObjLive.load(std::memory_order_relaxed);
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
    RegisterScriptHandle(engine);
    RegisterScriptAny(engine);
    RegisterScriptGrid(engine);

    auto ok = [](int r) { return r >= 0; };
    bool all = true;
    all &= ok(engine->RegisterGlobalFunction("string itos(int)", asFUNCTION(Itos), asCALL_CDECL));
    all &= ok(engine->RegisterGlobalFunction("string utos(uint)", asFUNCTION(Utos), asCALL_CDECL));
    all &= ok(engine->RegisterGlobalFunction("string i64tos(int64)", asFUNCTION(I64tos), asCALL_CDECL));
    all &= ok(engine->RegisterGlobalFunction("string u64tos(uint64)", asFUNCTION(U64tos), asCALL_CDECL));
    all &= ok(engine->RegisterGlobalFunction("string ftos(float)", asFUNCTION(Ftos), asCALL_CDECL));
    all &= ok(engine->RegisterGlobalFunction("string dtos(double)", asFUNCTION(Dtos), asCALL_CDECL));
    all &= ok(engine->RegisterGlobalFunction("int add2(int, int)", asFUNCTION(Add2), asCALL_CDECL));
    all &= ok(engine->RegisterGlobalFunction("int mul2i(int, int)", asFUNCTION(Mul2i), asCALL_CDECL));
    all &= ok(engine->RegisterGlobalFunction("int64 add64(int64, int64)", asFUNCTION(Add64), asCALL_CDECL));
    all &= ok(engine->RegisterGlobalFunction("float mul2f(float, float)", asFUNCTION(Mul2f), asCALL_CDECL));
    all &= ok(engine->RegisterGlobalFunction("double mul2d(double, double)", asFUNCTION(Mul2d), asCALL_CDECL));
    all &= ok(engine->RegisterGlobalFunction("void accumulate(int &out, int)", asFUNCTION(Accumulate), asCALL_CDECL));
    all &= ok(engine->RegisterGlobalFunction("void RaiseError()", asFUNCTION(RaiseError), asCALL_CDECL));
    all &= ok(engine->RegisterGlobalFunction("void PoisonStack()", asFUNCTION(PoisonStack), asCALL_CDECL));
    all &= ok(engine->RegisterGlobalFunction("void RunGC()", asFUNCTION(RunGC), asCALL_CDECL));
    all &= ok(engine->RegisterGlobalFunction("void RunGCStep()", asFUNCTION(RunGCStep), asCALL_CDECL));
    all &= ok(engine->RegisterGlobalFunction("int ReenterCallback(int)", asFUNCTION(ReenterCallback), asCALL_CDECL));

    // FastSysCall specializations + C++ std::exception throwers
    all &= ok(engine->RegisterGlobalFunction("int host_i32_0()", asFUNCTION(HostI32_0), asCALL_CDECL));
    all &= ok(engine->RegisterGlobalFunction("int host_i32_0_throw()", asFUNCTION(HostI32_0Throw), asCALL_CDECL));
    all &= ok(engine->RegisterGlobalFunction("int host_i32_1(int)", asFUNCTION(HostI32_1), asCALL_CDECL));
    all &= ok(engine->RegisterGlobalFunction("int host_i32_2_throw(int, int)", asFUNCTION(HostI32_2Throw), asCALL_CDECL));
    all &= ok(engine->RegisterGlobalFunction("int host_i32_3(int, int, int)", asFUNCTION(HostI32_3), asCALL_CDECL));
    all &= ok(engine->RegisterGlobalFunction("int host_i32_4(int, int, int, int)", asFUNCTION(HostI32_4), asCALL_CDECL));
    all &= ok(engine->RegisterGlobalFunction("void host_void_2(int, int)", asFUNCTION(HostVoid2), asCALL_CDECL));
    all &= ok(engine->RegisterGlobalFunction("int host_get_void_sink()", asFUNCTION(HostGetVoidSink), asCALL_CDECL));
    all &= ok(engine->RegisterGlobalFunction("int64 host_i64_1(int64)", asFUNCTION(HostI64_1), asCALL_CDECL));
    all &= ok(engine->RegisterGlobalFunction("int64 host_i64_2_throw(int64, int64)", asFUNCTION(HostI64_2Throw), asCALL_CDECL));
    all &= ok(engine->RegisterGlobalFunction("float host_f32_1(float)", asFUNCTION(HostF32_1), asCALL_CDECL));
    all &= ok(engine->RegisterGlobalFunction("double host_f64_1(double)", asFUNCTION(HostF64_1), asCALL_CDECL));

    // Additional calling conventions: GENERIC, STDCALL, THISCALL_ASGLOBAL
    all &= ok(engine->RegisterGlobalFunction("int host_generic_sum(int, int, int)", asFUNCTION(HostGenericSum), asCALL_GENERIC));
    all &= ok(engine->RegisterGlobalFunction("int host_stdcall_add(int, int)", asFUNCTION(HostStdCallAdd), kStdCallConv));
    all &= ok(engine->RegisterGlobalFunction("int host_service_compute(int)",
                                             asMETHOD(GlobalService, Compute), asCALL_THISCALL_ASGLOBAL, &g_globalService));

    // AS 2.38+ variadic & template functions
    all &= ok(engine->RegisterGlobalFunction("int var_sum(int ...)", asFUNCTION(HostVarSum), asCALL_GENERIC));
    all &= ok(engine->RegisterGlobalFunction("string var_join(const string &in, const ?&in ...)",
                                             asFUNCTION(HostVarJoin), asCALL_GENERIC));
    all &= ok(engine->RegisterGlobalFunction("T tmpl_pick<T>(T, T, bool)", asFUNCTION(HostTmplPick), asCALL_GENERIC));
    all &= ok(engine->RegisterGlobalFunction("int tmpl_type_size<T>(const T &in)", asFUNCTION(HostTmplTypeSize), asCALL_GENERIC));

    // HostBuf (asOBJ_REF + Thiscall1 THISCALL / OBJFIRST / OBJLAST / virtual / THISCALL_OBJFIRST / THISCALL_OBJLAST)
    all &= ok(engine->RegisterObjectType("HostBuf", 0, asOBJ_REF));
    all &= ok(engine->RegisterObjectBehaviour("HostBuf", asBEHAVE_FACTORY, "HostBuf@ f()",
                                              asFUNCTION(HostBufFactory), asCALL_CDECL));
    all &= ok(engine->RegisterObjectBehaviour("HostBuf", asBEHAVE_ADDREF, "void f()",
                                              asMETHOD(HostBuf, AddRef), asCALL_THISCALL));
    all &= ok(engine->RegisterObjectBehaviour("HostBuf", asBEHAVE_RELEASE, "void f()",
                                              asMETHOD(HostBuf, Release), asCALL_THISCALL));
    all &= ok(engine->RegisterObjectMethod("HostBuf", "int &opIndex(int)",
                                           asMETHOD(HostBuf, AtMember), asCALL_THISCALL));
    all &= ok(engine->RegisterObjectMethod("HostBuf", "int &at_first(int)",
                                           asFUNCTION(HostBufAtObjFirst), asCALL_CDECL_OBJFIRST));
    all &= ok(engine->RegisterObjectMethod("HostBuf", "int &at_last(int)",
                                           asFUNCTION(HostBufAtObjLast), asCALL_CDECL_OBJLAST));
    all &= ok(engine->RegisterObjectMethod("HostBuf", "int &at_virt(int)",
                                           asMETHOD(HostBuf, AtVirt), asCALL_THISCALL));
    all &= ok(engine->RegisterObjectMethod("HostBuf", "int aux_first(int)",
                                           asMETHOD(HostBufAux, First), asCALL_THISCALL_OBJFIRST, &g_hostBufAux));
    all &= ok(engine->RegisterObjectMethod("HostBuf", "int aux_last(int)",
                                           asMETHOD(HostBufAux, Last), asCALL_THISCALL_OBJLAST, &g_hostBufAux));

    // ScopedToken (asOBJ_REF | asOBJ_SCOPED)
    all &= ok(engine->RegisterObjectType("ScopedToken", 0, asOBJ_REF | asOBJ_SCOPED));
    all &= ok(engine->RegisterObjectBehaviour("ScopedToken", asBEHAVE_FACTORY, "ScopedToken@ f(int)",
                                              asFUNCTION(ScopedTokenFactory), asCALL_CDECL));
    all &= ok(engine->RegisterObjectBehaviour("ScopedToken", asBEHAVE_RELEASE, "void f()",
                                              asFUNCTION(ScopedTokenRelease), asCALL_CDECL_OBJLAST));
    all &= ok(engine->RegisterObjectMethod("ScopedToken", "int read() const",
                                           asMETHOD(ScopedToken, Read), asCALL_THISCALL));

    // NoCountBox (asOBJ_REF | asOBJ_NOCOUNT)
    all &= ok(engine->RegisterObjectType("NoCountBox", 0, asOBJ_REF | asOBJ_NOCOUNT));
    all &= ok(engine->RegisterObjectMethod("NoCountBox", "void set(int)", asMETHOD(NoCountBox, Set), asCALL_THISCALL));
    all &= ok(engine->RegisterObjectMethod("NoCountBox", "int get() const", asMETHOD(NoCountBox, Get), asCALL_THISCALL));
    all &= ok(engine->RegisterGlobalFunction("NoCountBox@ get_nocount_box()", asFUNCTION(GetNoCountBox), asCALL_CDECL));

    // NoHandleState (asOBJ_REF | asOBJ_NOHANDLE)
    all &= ok(engine->RegisterObjectType("NoHandleState", 0, asOBJ_REF | asOBJ_NOHANDLE));
    all &= ok(engine->RegisterObjectMethod("NoHandleState", "void reset(int)", asMETHOD(NoHandleState, Reset), asCALL_THISCALL));
    all &= ok(engine->RegisterObjectMethod("NoHandleState", "int add(int)", asMETHOD(NoHandleState, Add), asCALL_THISCALL));
    all &= ok(engine->RegisterGlobalProperty("NoHandleState g_hostState", &g_hostState));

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
#if defined(_MSC_VER) && defined(_M_ARM64)
    all &= ok(engine->RegisterGlobalFunction("Mat2d mat2d_mul(const Mat2d &in, const Mat2d &in)", asFUNCTION(Mat2dMulGeneric), asCALL_GENERIC));
#else
    all &= ok(engine->RegisterGlobalFunction("Mat2d mat2d_mul(const Mat2d &in, const Mat2d &in)", asFUNCTION(Mat2dMul), asCALL_CDECL));
#endif
    all &= ok(engine->RegisterGlobalFunction("double mat2d_det(const Mat2d &in)", asFUNCTION(Mat2dDet), asCALL_CDECL));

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
