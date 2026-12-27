#include "bytecode/helpers/all_helpers.h"
#include "bytecode/helpers/helper_context.h"
#include "bytecode/helpers/object_helpers.h"
#include "bytecode/helpers/runtime_helpers.h"

#include <as_callfunc.h>
#include <as_objecttype.h>
#include <as_scriptengine.h>
#include <as_scriptfunction.h>
#include <as_scriptobject.h>
#include <as_texts.h>

#include <cassert>
#include <cstring>

namespace asjit::bc::helpers {

void AddRefScriptObject(void* object) noexcept {
    static_cast<asCScriptObject*>(object)->asCScriptObject::AddRef();
}

void ReleaseScriptObject(void* object) {
    static_cast<asCScriptObject*>(object)->asCScriptObject::Release();
}

void RefCopyScriptObject(void** dst, void* src) {
    auto* current = static_cast<asCScriptObject*>(*dst);
    if (current) current->asCScriptObject::Release();
    if (src) static_cast<asCScriptObject*>(src)->asCScriptObject::AddRef();
    *dst = src;
}

void MoveScriptObject(void** dst, void** src) {
    auto* current = static_cast<asCScriptObject*>(*dst);
    if (current) current->asCScriptObject::Release();
    *dst = *src;
    *src = nullptr;
}

void ReleaseScriptFunction(void* func) {
    static_cast<asCScriptFunction*>(func)->Release();
}

void RefCopyScriptFunction(void** dst, void* src) {
    auto* current = static_cast<asCScriptFunction*>(*dst);
    if (current) current->Release();
    if (src) static_cast<asCScriptFunction*>(src)->AddRef();
    *dst = src;
}

void MoveScriptFunction(void** dst, void** src) {
    auto* current = static_cast<asCScriptFunction*>(*dst);
    if (current) current->Release();
    *dst = *src;
    *src = nullptr;
}

bool TryScriptObjectCast(void* object, asCObjectType* targetType) {
    auto* scriptObj = static_cast<asCScriptObject*>(object);
    auto* objType = static_cast<asCObjectType*>(scriptObj->asCScriptObject::GetObjectType());
    if (objType != targetType && !objType->Implements(targetType) && !objType->DerivesFrom(targetType)) {
        return false;
    }
    scriptObj->asCScriptObject::AddRef();
    return true;
}

void* CopyBytesHelper(void* dst, const void* src, asUINT bytes) noexcept {
    return std::memcpy(dst, src, bytes);
}

void* CreateScriptObject(asSVMRegisters* regs, asCObjectType* objectType) {
    auto* ctx = Ctx(regs);
    void* mem = ctx->m_engine->CallAlloc(objectType);
    ScriptObject_Construct(objectType, static_cast<asCScriptObject*>(mem));
    return mem;
}

int AllocScriptObject(asSVMRegisters* regs, asCObjectType* objectType,
                      asCScriptFunction* constructor, const asDWORD* nextBc) {
    auto* ctx = Ctx(regs);
    auto* mem = static_cast<asDWORD*>(ctx->m_engine->CallAlloc(objectType));
    ScriptObject_Construct(objectType, reinterpret_cast<asCScriptObject*>(mem));
    const asPWORD dstAddr = LoadUnaligned<asPWORD>(
        regs->stackPointer + constructor->GetSpaceNeededForArguments());
    if (auto** dst = reinterpret_cast<asDWORD**>(dstAddr); dst != nullptr) {
        *dst = mem;
    }
    PushPtr(regs, reinterpret_cast<asPWORD>(mem));
    return CallScriptFunction(regs, constructor, nextBc);
}

int BcAlloc(asSVMRegisters* regs, const asDWORD* bc) {
    auto* ctx = Ctx(regs);
    auto* objType = reinterpret_cast<asCObjectType*>(asBC_PTRARG(bc));
    const int funcId = asBC_INTARG(bc + AS_PTR_SIZE);
    if (objType->flags & asOBJ_SCRIPT_OBJECT) {
        return AllocScriptObject(regs, objType,
                                 ctx->m_engine->scriptFunctions[funcId],
                                 NextBc(bc, 2 + AS_PTR_SIZE));
    }

    auto* mem = static_cast<asDWORD*>(ctx->m_engine->CallAlloc(objType));
    if (funcId) {
        PushPtr(regs, reinterpret_cast<asPWORD>(mem));
        regs->programPointer = const_cast<asDWORD*>(bc);
        regs->stackPointer += CallSystemFunction(funcId, ctx);
    }
    auto** dst = reinterpret_cast<asDWORD**>(PopPtr(regs));
    if (dst) {
        *dst = mem;
    }
    regs->programPointer = NextBc(bc, 2 + AS_PTR_SIZE);

    if (regs->doProcessSuspend) {
        if (ctx->m_doSuspend) {
            ctx->m_status = asEXECUTION_SUSPENDED;
            return kJitBcExit;
        }
        if (ctx->m_status != asEXECUTION_ACTIVE) {
            ctx->m_engine->CallFree(mem);
            if (dst) *dst = nullptr;
            return kJitBcExit;
        }
    }
    return kJitBcContinue;
}

int BcFree(asSVMRegisters* regs, const asDWORD* bc) {
    auto* ctx = Ctx(regs);
    const int off = asBC_SWORDARG0(bc);
    const asPWORD ptr = LoadLocal<asPWORD>(regs, off);
    if (ptr != 0) {
        auto* objType = reinterpret_cast<asCObjectType*>(asBC_PTRARG(bc));
        asSTypeBehaviour* beh = &objType->beh;
        regs->programPointer = const_cast<asDWORD*>(bc);
        if (objType->flags & asOBJ_REF) {
            assert((objType->flags & asOBJ_NOCOUNT) || beh->release);
            if (beh->release) {
                ctx->m_engine->CallObjectMethod(reinterpret_cast<void*>(ptr), beh->release);
            }
        } else {
            if (beh->destruct) {
                ctx->m_engine->CallObjectMethod(reinterpret_cast<void*>(ptr), beh->destruct);
            } else if (objType->flags & asOBJ_LIST_PATTERN) {
                ctx->m_engine->DestroyList(reinterpret_cast<asBYTE*>(ptr), objType);
            }
            ctx->m_engine->CallFree(reinterpret_cast<void*>(ptr));
        }
        StoreLocal<asPWORD>(regs, off, 0);
    }
    regs->programPointer = NextBc(bc, 1 + AS_PTR_SIZE);
    if (ctx->m_doAbort) {
        ctx->m_status = asEXECUTION_ABORTED;
        return kJitBcExit;
    }
    if (ctx->m_status != asEXECUTION_ACTIVE) {
        return kJitBcExit;
    }
    return kJitBcContinue;
}

int BcLoadObj(asSVMRegisters* regs, const asDWORD* bc) {
    const int off = asBC_SWORDARG0(bc);
    const asPWORD obj = LoadLocal<asPWORD>(regs, off);
    regs->objectType = nullptr;
    regs->objectRegister = reinterpret_cast<void*>(obj);
    StoreLocal<asPWORD>(regs, off, 0);
    regs->programPointer = NextBc(bc, 1);
    return kJitBcContinue;
}

int BcStoreObj(asSVMRegisters* regs, const asDWORD* bc) {
    StoreLocal<asPWORD>(regs, asBC_SWORDARG0(bc), reinterpret_cast<asPWORD>(regs->objectRegister));
    regs->objectRegister = nullptr;
    regs->programPointer = NextBc(bc, 1);
    return kJitBcContinue;
}

int BcGetObj(asSVMRegisters* regs, const asDWORD* bc) {
    asDWORD* slot = regs->stackPointer + asBC_WORDARG0(bc);
    const auto offset = static_cast<int>(LoadUnaligned<asPWORD>(slot));
    const asPWORD val = LoadLocal<asPWORD>(regs, offset);
    StoreUnaligned<asPWORD>(slot, val);
    StoreLocal<asPWORD>(regs, offset, 0);
    regs->programPointer = NextBc(bc, 1);
    return kJitBcContinue;
}

int BcGetObjRef(asSVMRegisters* regs, const asDWORD* bc) {
    asDWORD* slot = regs->stackPointer + asBC_WORDARG0(bc);
    const auto offset = static_cast<int>(LoadUnaligned<asPWORD>(slot));
    StoreUnaligned<asPWORD>(slot, LoadLocal<asPWORD>(regs, offset));
    regs->programPointer = NextBc(bc, 1);
    return kJitBcContinue;
}

int BcGetRef(asSVMRegisters* regs, const asDWORD* bc) {
    asDWORD* slot = regs->stackPointer + asBC_WORDARG0(bc);
    const auto offset = static_cast<int>(LoadUnaligned<asPWORD>(slot));
    const auto addr = reinterpret_cast<asPWORD>(regs->stackFramePointer - offset);
    StoreUnaligned<asPWORD>(slot, addr);
    regs->programPointer = NextBc(bc, 1);
    return kJitBcContinue;
}

int BcRefCpy(asSVMRegisters* regs, const asDWORD* bc) {
    auto* ctx = Ctx(regs);
    auto* objType = reinterpret_cast<asCObjectType*>(asBC_PTRARG(bc));
    asSTypeBehaviour* beh = &objType->beh;
    auto** dst = reinterpret_cast<void**>(PopPtr(regs));
    auto* src = reinterpret_cast<void*>(LoadUnaligned<asPWORD>(regs->stackPointer));
    regs->programPointer = const_cast<asDWORD*>(bc);
    if (!(objType->flags & (asOBJ_NOCOUNT | asOBJ_VALUE))) {
        if (*dst != nullptr && beh->release) {
            ctx->m_engine->CallObjectMethod(*dst, beh->release);
        }
        if (src != nullptr && beh->addref) {
            ctx->m_engine->CallObjectMethod(src, beh->addref);
        }
    }
    *dst = src;
    regs->programPointer = NextBc(bc, 1 + AS_PTR_SIZE);
    return kJitBcContinue;
}

int BcRefCpyV(asSVMRegisters* regs, const asDWORD* bc) {
    auto* ctx = Ctx(regs);
    auto* objType = reinterpret_cast<asCObjectType*>(asBC_PTRARG(bc));
    asSTypeBehaviour* beh = &objType->beh;
    auto** dst = reinterpret_cast<void**>(regs->stackFramePointer - asBC_SWORDARG0(bc));
    auto* src = reinterpret_cast<void*>(LoadUnaligned<asPWORD>(regs->stackPointer));
    regs->programPointer = const_cast<asDWORD*>(bc);
    if (!(objType->flags & (asOBJ_NOCOUNT | asOBJ_VALUE))) {
        void* prev = LoadUnaligned<void*>(dst);
        if (prev != nullptr && beh->release) {
            ctx->m_engine->CallObjectMethod(prev, beh->release);
        }
        if (src != nullptr && beh->addref) {
            ctx->m_engine->CallObjectMethod(src, beh->addref);
        }
    }
    StoreUnaligned<void*>(dst, src);
    regs->programPointer = NextBc(bc, 1 + AS_PTR_SIZE);
    if (ctx->m_doAbort) {
        ctx->m_status = asEXECUTION_ABORTED;
        return kJitBcExit;
    }
    if (ctx->m_status != asEXECUTION_ACTIVE) {
        return kJitBcExit;
    }
    return kJitBcContinue;
}

int BcChkRef(asSVMRegisters* regs, const asDWORD* bc) {
    if (LoadUnaligned<asPWORD>(regs->stackPointer) == 0) [[unlikely]] {
        regs->programPointer = const_cast<asDWORD*>(bc);
        Ctx(regs)->SetInternalException(TXT_NULL_POINTER_ACCESS);
        return kJitBcExit;
    }
    regs->programPointer = NextBc(bc, 1);
    return kJitBcContinue;
}

int BcChkRefS(asSVMRegisters* regs, const asDWORD* bc) {
    const auto* ptr = reinterpret_cast<const void*>(LoadUnaligned<asPWORD>(regs->stackPointer));
    if (!ptr || LoadUnaligned<asPWORD>(ptr) == 0) [[unlikely]] {
        regs->programPointer = const_cast<asDWORD*>(bc);
        Ctx(regs)->SetInternalException(TXT_NULL_POINTER_ACCESS);
        return kJitBcExit;
    }
    regs->programPointer = NextBc(bc, 1);
    return kJitBcContinue;
}

int BcChkNullV(asSVMRegisters* regs, const asDWORD* bc) {
    if (LoadLocal<asPWORD>(regs, asBC_SWORDARG0(bc)) == 0) [[unlikely]] {
        regs->programPointer = const_cast<asDWORD*>(bc);
        Ctx(regs)->SetInternalException(TXT_NULL_POINTER_ACCESS);
        return kJitBcExit;
    }
    regs->programPointer = NextBc(bc, 1);
    return kJitBcContinue;
}

int BcChkNullS(asSVMRegisters* regs, const asDWORD* bc) {
    if (LoadUnaligned<asPWORD>(regs->stackPointer + asBC_WORDARG0(bc)) == 0) [[unlikely]] {
        regs->programPointer = const_cast<asDWORD*>(bc);
        Ctx(regs)->SetInternalException(TXT_NULL_POINTER_ACCESS);
        return kJitBcExit;
    }
    regs->programPointer = NextBc(bc, 1);
    return kJitBcContinue;
}

int BcCast(asSVMRegisters* regs, const asDWORD* bc) {
    auto* ctx = Ctx(regs);
    auto** slot = reinterpret_cast<void**>(PopPtr(regs));
    if (slot && *slot) {
        const asDWORD typeId = asBC_DWORDARG(bc);
        auto* obj = static_cast<asCScriptObject*>(*slot);
        auto* objType = static_cast<asCObjectType*>(obj->asCScriptObject::GetObjectType());
        asCObjectType* to = ctx->m_engine->GetObjectTypeFromTypeId(static_cast<int>(typeId));
        assert(objType->flags & asOBJ_SCRIPT_OBJECT);
        assert(to && (to->flags & asOBJ_SCRIPT_OBJECT));
        if (objType == to || objType->Implements(to) || objType->DerivesFrom(to)) {
            regs->objectType = nullptr;
            regs->objectRegister = obj;
            obj->asCScriptObject::AddRef();
        }
    }
    regs->programPointer = NextBc(bc, 2);
    return kJitBcContinue;
}

int BcAllocMem(asSVMRegisters* regs, const asDWORD* bc) {
    const asUINT size = asBC_DWORDARG(bc);
    auto* mem = asNEWARRAY(asBYTE, size);
    std::memset(mem, 0, size);
    StoreLocal<asPWORD>(regs, asBC_SWORDARG0(bc), reinterpret_cast<asPWORD>(mem));
    regs->programPointer = NextBc(bc, 2);
    return kJitBcContinue;
}

int BcSetListSize(asSVMRegisters* regs, const asDWORD* bc) {
    auto* base = reinterpret_cast<asBYTE*>(LoadLocal<asPWORD>(regs, asBC_SWORDARG0(bc)));
    assert(base != nullptr);
    StoreUnaligned<asUINT>(base + asBC_DWORDARG(bc), asBC_DWORDARG(bc + 1));
    regs->programPointer = NextBc(bc, 3);
    return kJitBcContinue;
}

int BcPshListElmnt(asSVMRegisters* regs, const asDWORD* bc) {
    auto* base = reinterpret_cast<asBYTE*>(LoadLocal<asPWORD>(regs, asBC_SWORDARG0(bc)));
    assert(base != nullptr);
    PushPtr(regs, reinterpret_cast<asPWORD>(base + asBC_DWORDARG(bc)));
    regs->programPointer = NextBc(bc, 2);
    return kJitBcContinue;
}

int BcSetListType(asSVMRegisters* regs, const asDWORD* bc) {
    auto* base = reinterpret_cast<asBYTE*>(LoadLocal<asPWORD>(regs, asBC_SWORDARG0(bc)));
    assert(base != nullptr);
    StoreUnaligned<asUINT>(base + asBC_DWORDARG(bc), asBC_DWORDARG(bc + 1));
    regs->programPointer = NextBc(bc, 3);
    return kJitBcContinue;
}

} // namespace asjit::bc::helpers
