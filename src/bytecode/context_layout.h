#pragma once

#include <angelscript.h>
#include <as_context.h>
#include <as_scriptfunction.h>
#include <as_scriptobject.h>

#include <cstddef>
#include <cstdint>

#if defined(__GNUC__) || defined(__clang__)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Winvalid-offsetof"
#endif

namespace asjit::bc {

inline constexpr uint32_t kPtrSize   = static_cast<uint32_t>(sizeof(asPWORD));
inline constexpr uint32_t kPtrShift  = kPtrSize == 8 ? 3u : 2u;
inline constexpr uint32_t kDwordSize = static_cast<uint32_t>(sizeof(asDWORD));

static_assert(kPtrSize == AS_PTR_SIZE * kDwordSize,
              "AS_PTR_SIZE must match sizeof(asPWORD) / sizeof(asDWORD)");
static_assert(kPtrSize == 4u || kPtrSize == 8u, "Only 32-bit and 64-bit targets are supported");

// asSVMRegisters offsets
inline constexpr uint32_t kRegProgramPointer    = static_cast<uint32_t>(offsetof(asSVMRegisters, programPointer));
inline constexpr uint32_t kRegStackFramePointer = static_cast<uint32_t>(offsetof(asSVMRegisters, stackFramePointer));
inline constexpr uint32_t kRegStackPointer      = static_cast<uint32_t>(offsetof(asSVMRegisters, stackPointer));
inline constexpr uint32_t kRegValueRegister     = static_cast<uint32_t>(offsetof(asSVMRegisters, valueRegister));
inline constexpr uint32_t kRegObjectRegister    = static_cast<uint32_t>(offsetof(asSVMRegisters, objectRegister));
inline constexpr uint32_t kRegObjectType        = static_cast<uint32_t>(offsetof(asSVMRegisters, objectType));
inline constexpr uint32_t kRegDoProcessSuspend  = static_cast<uint32_t>(offsetof(asSVMRegisters, doProcessSuspend));
inline constexpr uint32_t kRegCtx               = static_cast<uint32_t>(offsetof(asSVMRegisters, ctx));

// asCContext offsets
inline constexpr uint32_t kCtxStatus                = static_cast<uint32_t>(offsetof(asCContext, m_status));
inline constexpr uint32_t kCtxCurrentFunction       = static_cast<uint32_t>(offsetof(asCContext, m_currentFunction));
inline constexpr uint32_t kCtxCallingSystemFunction = static_cast<uint32_t>(offsetof(asCContext, m_callingSystemFunction));
inline constexpr uint32_t kCtxCallStack             = static_cast<uint32_t>(offsetof(asCContext, m_callStack));
inline constexpr uint32_t kCtxStackBlocks           = static_cast<uint32_t>(offsetof(asCContext, m_stackBlocks));
inline constexpr uint32_t kCtxStackIndex            = static_cast<uint32_t>(offsetof(asCContext, m_stackIndex));

// asCArray<T> public offsets (public in AngelScript 2.39+)
inline constexpr uint32_t kArrayData      = static_cast<uint32_t>(offsetof(asCArray<size_t>, array));
inline constexpr uint32_t kArrayLength    = static_cast<uint32_t>(offsetof(asCArray<size_t>, length));
inline constexpr uint32_t kArrayMaxLength = static_cast<uint32_t>(offsetof(asCArray<size_t>, maxLength));

static_assert(offsetof(asCArray<asDWORD*>, array) == kArrayData);
static_assert(offsetof(asCArray<asDWORD*>, length) == kArrayLength);
static_assert(offsetof(asCArray<asDWORD*>, maxLength) == kArrayMaxLength);
static_assert(sizeof(size_t) == sizeof(asPWORD), "callStack element size must match asPWORD");

// CallStack frame slot byte offsets (matching asCContext::PushCallState / PopCallState)
inline constexpr uint32_t kCallFrameBytes      = static_cast<uint32_t>(CALLSTACK_FRAME_SIZE) * kPtrSize;
inline constexpr uint32_t kCallFrameFpOff      = 0u * kPtrSize;
inline constexpr uint32_t kCallFrameFuncOff    = 1u * kPtrSize;
inline constexpr uint32_t kCallFramePcOff      = 2u * kPtrSize;
inline constexpr uint32_t kCallFrameSpOff      = 3u * kPtrSize;
inline constexpr uint32_t kCallFrameStackIdxOff = 4u * kPtrSize;

// asCScriptFunction / ScriptFunctionData offsets
inline constexpr uint32_t kFnScriptData      = static_cast<uint32_t>(offsetof(asCScriptFunction, scriptData));
inline constexpr uint32_t kDataByteCode      = static_cast<uint32_t>(offsetof(asCScriptFunction::ScriptFunctionData, byteCode));
inline constexpr uint32_t kDataVariableSpace = static_cast<uint32_t>(offsetof(asCScriptFunction::ScriptFunctionData, variableSpace));
inline constexpr uint32_t kDataStackNeeded   = static_cast<uint32_t>(offsetof(asCScriptFunction::ScriptFunctionData, stackNeeded));
inline constexpr uint32_t kDataJitFunction   = static_cast<uint32_t>(offsetof(asCScriptFunction::ScriptFunctionData, jitFunction));

// asCScriptObject layout (objType is public; refCount & gcFlag/hasRefCountReachedZero are protected)
inline constexpr uint32_t kScriptObjTypeOff  = static_cast<uint32_t>(offsetof(asCScriptObject, objType));

namespace detail {
struct ScriptObjectLayoutProbe : asCScriptObject {
    static constexpr uint32_t RefCountOff() noexcept {
        return static_cast<uint32_t>(offsetof(ScriptObjectLayoutProbe, refCount));
    }
    static constexpr uint32_t DestructCalledOff() noexcept {
        return static_cast<uint32_t>(offsetof(ScriptObjectLayoutProbe, isDestructCalled));
    }
};
} // namespace detail

static_assert(sizeof(asCAtomic) == 4, "asCAtomic must be 4 bytes");
inline constexpr uint32_t kScriptObjRefCountOff = detail::ScriptObjectLayoutProbe::RefCountOff();
inline constexpr uint32_t kScriptObjFlagsOff    = kScriptObjRefCountOff + 4u;
static_assert(detail::ScriptObjectLayoutProbe::DestructCalledOff() == kScriptObjFlagsOff + 1u,
              "gcFlag/hasRefCountReachedZero bitfields must occupy single byte between refCount and isDestructCalled");

} // namespace asjit::bc

#if defined(__GNUC__) || defined(__clang__)
#pragma GCC diagnostic pop
#endif
