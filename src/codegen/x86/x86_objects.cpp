#include "codegen/x86/x86_emit_context.h"
#include "codegen/x86/x86_local_cache.h"
#include "bytecode/helpers/object_helpers.h"

#include <as_objecttype.h>
#include <as_scriptengine.h>
#include <as_scriptfunction.h>
#include <as_texts.h>

namespace asjit::codegen::x86be {

namespace {

// Inline thread-safe, GC-safe AddRef fast path for asCScriptObject (falls back to C++ if gcFlag/hasReachedZero set).
bool EmitInlineAddRefScriptObject(X86EmitContext& ctx, const asmjit::x86::Gp& obj) {
    using namespace asmjit;
    auto& cc = ctx.cc;
    Label slow = cc.new_label(), done = cc.new_label();
    cc.cmp(x86::byte_ptr(obj, bc::kScriptObjFlagsOff), 0);
    cc.jne(slow);
    cc.lock().inc(x86::dword_ptr(obj, bc::kScriptObjRefCountOff));
    cc.jmp(done);

    cc.bind(slow);
    InvokeNode* inv = nullptr;
    if (ctx.InvokeNoFlush(Out(inv), Imm(reinterpret_cast<intptr_t>(&bc::helpers::AddRefScriptObject)),
                          FuncSignature::build<void, void*>()) != Error::kOk) {
        return false;
    }
    inv->set_arg(0, obj);
    cc.bind(done);
    return true;
}

// Inline thread-safe, GC-safe, weakref-safe Release fast path for asCScriptObject:
// atomically decrements refCount when flags==0 && refCount > 1; falls back to C++ ReleaseScriptObject otherwise.
bool EmitInlineReleaseScriptObject(X86EmitContext& ctx, const asmjit::x86::Gp& obj, const asDWORD* ip) {
    using namespace asmjit;
    auto& cc = ctx.cc;
    Label slow = cc.new_label(), done = cc.new_label();

    cc.cmp(x86::byte_ptr(obj, bc::kScriptObjFlagsOff), 0);
    cc.jne(slow);
    x86::Gp cur = cc.new_gp32("rcCur");
    x86::Gp nxt = cc.new_gp32("rcNxt");
    cc.mov(cur, x86::dword_ptr(obj, bc::kScriptObjRefCountOff));
    cc.cmp(cur, 1);
    cc.jbe(slow);
    cc.lea(nxt, x86::ptr(cur, -1));
    cc.lock().cmpxchg(x86::dword_ptr(obj, bc::kScriptObjRefCountOff), nxt, cur);
    cc.je(done);

    cc.bind(slow);
    ctx.StoreImmPtr(ctx.PtrMem(ctx.regs, bc::kRegProgramPointer), ip);
    InvokeNode* inv = nullptr;
    if (ctx.InvokeNoFlush(Out(inv), Imm(reinterpret_cast<intptr_t>(&bc::helpers::ReleaseScriptObject)),
                          FuncSignature::build<void, void*>()) != Error::kOk) {
        return false;
    }
    inv->set_arg(0, obj);
    cc.bind(done);
    return true;
}

bool EmitInlineRefCopyOrMove(X86EmitContext& ctx,
                             const asmjit::x86::Gp& dstSlot,
                             const asmjit::x86::Gp& srcObj,
                             bool isFunc,
                             const asDWORD* ip) {
    using namespace asmjit;
    auto& cc = ctx.cc;
    if (isFunc) {
        ctx.StoreImmPtr(ctx.PtrMem(ctx.regs, bc::kRegProgramPointer), ip);
        InvokeNode* inv = nullptr;
        if (ctx.InvokeNoFlush(Out(inv), Imm(reinterpret_cast<intptr_t>(&bc::helpers::RefCopyScriptFunction)),
                              FuncSignature::build<void, void**, void*>()) != Error::kOk) {
            return false;
        }
        inv->set_arg(0, dstSlot);
        inv->set_arg(1, srcObj);
        return true;
    }

    // Fast path for asCScriptObject: skip if old == src; otherwise inline AddRef(src) + store + Release(old)
    x86::Gp oldObj = cc.new_gp_ptr("rcOld");
    Label done = cc.new_label(), skipAdd = cc.new_label(), skipRel = cc.new_label();
    cc.mov(oldObj, ctx.PtrMem(dstSlot));
    cc.cmp(oldObj, srcObj);
    cc.je(done);

    cc.test(srcObj, srcObj);
    cc.jz(skipAdd);
    if (!EmitInlineAddRefScriptObject(ctx, srcObj)) return false;
    cc.bind(skipAdd);

    cc.mov(ctx.PtrMem(dstSlot), srcObj);

    cc.test(oldObj, oldObj);
    cc.jz(skipRel);
    if (!EmitInlineReleaseScriptObject(ctx, oldObj, ip)) return false;
    cc.bind(skipRel);

    cc.bind(done);
    return true;
}

} // namespace

EmitStatus EmitObjects(X86EmitContext& ctx,
                       size_t index,
                       const bc::Instruction& inst,
                       const asDWORD* ip) {
    using namespace asmjit;
    auto& cc = ctx.cc;

    switch (inst.op) {
    case asBC_PshVPtr: {
        if (const uint8_t span = ctx.fa.peephole.refCopySpan[index]; span != 0) {
            const asDWORD* copyIp = ctx.fa.decoded.IpOf(index + 1);
            auto* objType = reinterpret_cast<asCObjectType*>(asBC_PTRARG(copyIp));
            const bool isFunc = (objType->flags & asOBJ_FUNCDEF) != 0;
            const int32_t srcOff = asBC_SWORDARG0(ip);
            const int32_t dstOff = asBC_SWORDARG0(copyIp);

            if (span == 4) {
                // Inline Move: transfer pointer directly and only Release if previous *dst != nullptr
                x86::Gp oldObj = cc.new_gp_ptr("mvOld");
                x86::Gp newObj = cc.new_gp_ptr("mvNew");
                Label skipRel = cc.new_label();
                cc.mov(oldObj, ctx.PtrMem(ctx.fp, -dstOff * 4));
                cc.mov(newObj, ctx.PtrMem(ctx.fp, -srcOff * 4));
                cc.mov(ctx.PtrMem(ctx.fp, -dstOff * 4), newObj);
                cc.mov(ctx.PtrMem(ctx.fp, -srcOff * 4), 0);
                cc.test(oldObj, oldObj);
                cc.jz(skipRel);
                if (isFunc) {
                    ctx.StoreImmPtr(ctx.PtrMem(ctx.regs, bc::kRegProgramPointer), copyIp);
                    InvokeNode* inv = nullptr;
                    if (ctx.InvokeNoFlush(Out(inv), Imm(reinterpret_cast<intptr_t>(&bc::helpers::ReleaseScriptFunction)),
                                          FuncSignature::build<void, void*>()) != Error::kOk) {
                        return EmitStatus::Error;
                    }
                    inv->set_arg(0, oldObj);
                } else {
                    if (!EmitInlineReleaseScriptObject(ctx, oldObj, copyIp)) return EmitStatus::Error;
                }
                cc.bind(skipRel);
            } else {
                x86::Gp dstSlot = cc.new_gp_ptr("refDstSlot");
                x86::Gp srcObj = cc.new_gp_ptr("refSrcObj");
                cc.lea(dstSlot, x86::ptr(ctx.fp, -dstOff * 4));
                cc.mov(srcObj, ctx.PtrMem(ctx.fp, -srcOff * 4));
                if (!EmitInlineRefCopyOrMove(ctx, dstSlot, srcObj, isFunc, copyIp)) {
                    return EmitStatus::Error;
                }
            }
            const auto& last = ctx.fa.decoded.instructions[index + span - 1];
            ctx.StoreImmPtr(ctx.PtrMem(ctx.regs, bc::kRegProgramPointer),
                            ctx.fa.decoded.bytecode.data() + last.off + last.size);
            return EmitStatus::Success;
        }

        x86::Gp sp = cc.new_gp_ptr("sp");
        x86::Gp val = cc.new_gp_ptr("vptr");
        ctx.LoadSp(sp);
        cc.sub(sp, static_cast<int32_t>(bc::kPtrSize));
        ctx.locals.LoadPtr(asBC_SWORDARG0(ip), val);
        cc.mov(ctx.PtrMem(sp), val);
        ctx.StoreSp(sp);
        return EmitStatus::Success;
    }

    case asBC_ALLOC: {
        auto* objType = reinterpret_cast<asCObjectType*>(asBC_PTRARG(ip));
        if (!objType || !(objType->flags & asOBJ_SCRIPT_OBJECT)) {
            return ctx.EmitHelperCall(inst, ip) ? EmitStatus::Success : EmitStatus::Error;
        }
        auto* ctor = ctx.engine->scriptFunctions[asBC_INTARG(ip + AS_PTR_SIZE)];
        InvokeNode* inv = nullptr;
        if (ctx.SafeInvoke(Out(inv), Imm(reinterpret_cast<intptr_t>(&bc::helpers::AllocScriptObject)),
                           FuncSignature::build<int, asSVMRegisters*, asCObjectType*,
                                                asCScriptFunction*, const asDWORD*>()) != Error::kOk) {
            return EmitStatus::Error;
        }
        x86::Gp res = cc.new_gp32("allocRes");
        inv->set_arg(0, ctx.regs);
        inv->set_arg(1, Imm(reinterpret_cast<intptr_t>(objType)));
        inv->set_arg(2, Imm(reinterpret_cast<intptr_t>(ctor)));
        inv->set_arg(3, Imm(reinterpret_cast<intptr_t>(ip + inst.size)));
        inv->set_ret(0, res);
        cc.test(res, res);
        cc.jnz(ctx.exitLabel);
        return EmitStatus::Success;
    }

    case asBC_FREE: {
        auto* objType = reinterpret_cast<asCObjectType*>(asBC_PTRARG(ip));
        const bool isScript = objType && (objType->flags & asOBJ_SCRIPT_OBJECT) != 0;
        const bool isFunc   = objType && (objType->flags & asOBJ_FUNCDEF) != 0;
        if (!isScript && !isFunc) {
            return ctx.EmitHelperCall(inst, ip) ? EmitStatus::Success : EmitStatus::Error;
        }

        const int32_t off = asBC_SWORDARG0(ip);
        x86::Gp obj = cc.new_gp_ptr("freeObj");
        Label done = cc.new_label();
        cc.mov(obj, ctx.PtrMem(ctx.fp, -off * 4));
        cc.test(obj, obj);
        cc.jz(done);

        if (isFunc) {
            ctx.StoreImmPtr(ctx.PtrMem(ctx.regs, bc::kRegProgramPointer), ip);
            InvokeNode* inv = nullptr;
            if (ctx.InvokeNoFlush(Out(inv), Imm(reinterpret_cast<intptr_t>(&bc::helpers::ReleaseScriptFunction)),
                                  FuncSignature::build<void, void*>()) != Error::kOk) {
                return EmitStatus::Error;
            }
            inv->set_arg(0, obj);
        } else {
            if (!EmitInlineReleaseScriptObject(ctx, obj, ip)) return EmitStatus::Error;
        }
        cc.mov(ctx.PtrMem(ctx.fp, -off * 4), 0);
        cc.bind(done);
        ctx.StoreImmPtr(ctx.PtrMem(ctx.regs, bc::kRegProgramPointer), ip + inst.size);
        return EmitStatus::Success;
    }

    case asBC_STOREOBJ: {
        x86::Gp obj = cc.new_gp_ptr("obj");
        cc.mov(obj, ctx.PtrMem(ctx.regs, bc::kRegObjectRegister));
        cc.mov(ctx.PtrMem(ctx.fp, -asBC_SWORDARG0(ip) * 4), obj);
        cc.mov(ctx.PtrMem(ctx.regs, bc::kRegObjectRegister), 0);
        return EmitStatus::Success;
    }

    case asBC_LOADOBJ: {
        const int32_t off = asBC_SWORDARG0(ip);
        x86::Gp obj = cc.new_gp_ptr("obj");
        cc.mov(obj, ctx.PtrMem(ctx.fp, -off * 4));
        cc.mov(ctx.PtrMem(ctx.regs, bc::kRegObjectType), 0);
        cc.mov(ctx.PtrMem(ctx.regs, bc::kRegObjectRegister), obj);
        cc.mov(ctx.PtrMem(ctx.fp, -off * 4), 0);
        return EmitStatus::Success;
    }

    case asBC_GETOBJ:
    case asBC_GETOBJREF:
    case asBC_GETREF: {
        x86::Gp sp = cc.new_gp_ptr("sp");
        x86::Gp slot = cc.new_gp_ptr("slot");
        x86::Gp off = cc.new_gp_ptr("off");
        x86::Gp val = cc.new_gp_ptr("val");
        ctx.LoadSp(sp);
        cc.lea(slot, x86::ptr(sp, static_cast<int32_t>(asBC_WORDARG0(ip)) * 4));
        cc.mov(off, ctx.PtrMem(slot));
        cc.shl(off, 2);
        cc.neg(off);
        if (inst.op == asBC_GETREF) {
            cc.lea(val, x86::ptr(ctx.fp, off));
            cc.mov(ctx.PtrMem(slot), val);
        } else {
            cc.mov(val, ctx.PtrMem(ctx.fp, off, 0));
            cc.mov(ctx.PtrMem(slot), val);
            if (inst.op == asBC_GETOBJ) {
                cc.mov(ctx.PtrMem(ctx.fp, off, 0), 0);
            }
        }
        return EmitStatus::Success;
    }

    case asBC_REFCPY:
    case asBC_RefCpyV: {
        auto* objType = reinterpret_cast<asCObjectType*>(asBC_PTRARG(ip));
        const bool isScript = objType && (objType->flags & asOBJ_SCRIPT_OBJECT) != 0;
        const bool isFunc   = objType && (objType->flags & asOBJ_FUNCDEF) != 0;
        if (!isScript && !isFunc) {
            return ctx.EmitHelperCall(inst, ip) ? EmitStatus::Success : EmitStatus::Error;
        }
        x86::Gp sp = cc.new_gp_ptr("sp");
        x86::Gp dst = cc.new_gp_ptr("dst");
        x86::Gp src = cc.new_gp_ptr("src");
        ctx.LoadSp(sp);
        if (inst.op == asBC_REFCPY) {
            cc.mov(dst, ctx.PtrMem(sp));
            cc.add(sp, static_cast<int32_t>(bc::kPtrSize));
            ctx.StoreSp(sp);
        } else {
            cc.lea(dst, x86::ptr(ctx.fp, -asBC_SWORDARG0(ip) * 4));
        }
        cc.mov(src, ctx.PtrMem(sp));
        if (!EmitInlineRefCopyOrMove(ctx, dst, src, isFunc, ip)) {
            return EmitStatus::Error;
        }
        ctx.StoreImmPtr(ctx.PtrMem(ctx.regs, bc::kRegProgramPointer), ip + inst.size);
        return EmitStatus::Success;
    }

    case asBC_Cast: {
        auto* targetType = ctx.engine->GetObjectTypeFromTypeId(static_cast<int>(asBC_DWORDARG(ip)));
        if (!targetType || !(targetType->flags & asOBJ_SCRIPT_OBJECT)) {
            return EmitStatus::Unhandled;
        }
        x86::Gp sp = cc.new_gp_ptr("castSp");
        x86::Gp slot = cc.new_gp_ptr("castSlot");
        x86::Gp obj = cc.new_gp_ptr("castObj");
        Label done = cc.new_label();
        ctx.LoadSp(sp);
        cc.mov(slot, ctx.PtrMem(sp));
        cc.test(slot, slot);
        cc.jz(done);
        cc.mov(obj, ctx.PtrMem(slot));
        cc.test(obj, obj);
        cc.jz(done);

        InvokeNode* inv = nullptr;
        if (ctx.InvokeNoFlush(Out(inv), Imm(reinterpret_cast<intptr_t>(&bc::helpers::TryScriptObjectCast)),
                              FuncSignature::build<bool, void*, asCObjectType*>()) != Error::kOk) {
            return EmitStatus::Error;
        }
        x86::Gp ok = cc.new_gp32("castOk");
        inv->set_arg(0, obj);
        inv->set_arg(1, Imm(reinterpret_cast<intptr_t>(targetType)));
        inv->set_ret(0, ok);
        cc.test(ok.r8(), ok.r8());
        cc.jz(done);
        cc.mov(ctx.PtrMem(ctx.regs, bc::kRegObjectType), 0);
        cc.mov(ctx.PtrMem(ctx.regs, bc::kRegObjectRegister), obj);

        cc.bind(done);
        cc.add(sp, static_cast<int32_t>(bc::kPtrSize));
        ctx.StoreSp(sp);
        ctx.StoreImmPtr(ctx.PtrMem(ctx.regs, bc::kRegProgramPointer), ip + inst.size);
        return EmitStatus::Success;
    }

    case asBC_CHKREF: {
        x86::Gp sp = cc.new_gp_ptr("sp");
        x86::Gp addr = cc.new_gp_ptr("addr");
        Label ok = cc.new_label();
        ctx.LoadSp(sp);
        cc.mov(addr, ctx.PtrMem(sp));
        cc.test(addr, addr);
        cc.jnz(ok);
        if (!ctx.EmitInternalException(index, ip, TXT_NULL_POINTER_ACCESS)) return EmitStatus::Error;
        cc.bind(ok);
        return EmitStatus::Success;
    }

    case asBC_ChkRefS: {
        x86::Gp sp = cc.new_gp_ptr("sp");
        x86::Gp addr = cc.new_gp_ptr("addr");
        x86::Gp obj = cc.new_gp_ptr("obj");
        Label fail = cc.new_label(), ok = cc.new_label();
        ctx.LoadSp(sp);
        cc.mov(addr, ctx.PtrMem(sp));
        cc.test(addr, addr);
        cc.jz(fail);
        cc.mov(obj, ctx.PtrMem(addr));
        cc.test(obj, obj);
        cc.jnz(ok);
        cc.bind(fail);
        if (!ctx.EmitInternalException(index, ip, TXT_NULL_POINTER_ACCESS)) return EmitStatus::Error;
        cc.bind(ok);
        return EmitStatus::Success;
    }

    case asBC_ChkNullS: {
        x86::Gp sp = cc.new_gp_ptr("sp");
        x86::Gp val = cc.new_gp_ptr("val");
        Label ok = cc.new_label();
        ctx.LoadSp(sp);
        cc.mov(val, ctx.PtrMem(sp, static_cast<int32_t>(asBC_WORDARG0(ip)) * 4));
        cc.test(val, val);
        cc.jnz(ok);
        if (!ctx.EmitInternalException(index, ip, TXT_NULL_POINTER_ACCESS)) return EmitStatus::Error;
        cc.bind(ok);
        return EmitStatus::Success;
    }

    case asBC_COPY: {
        x86::Gp sp = cc.new_gp_ptr("sp");
        x86::Gp dst = cc.new_gp_ptr("dst");
        x86::Gp src = cc.new_gp_ptr("src");
        Label fail = cc.new_label(), done = cc.new_label();
        ctx.LoadSp(sp);
        cc.mov(dst, ctx.PtrMem(sp));
        cc.add(sp, static_cast<int32_t>(bc::kPtrSize));
        cc.mov(src, ctx.PtrMem(sp));
        cc.test(dst, dst);
        cc.jz(fail);
        cc.test(src, src);
        cc.jz(fail);
        InvokeNode* inv = nullptr;
        if (ctx.InvokeNoFlush(Out(inv), Imm(reinterpret_cast<intptr_t>(&bc::helpers::CopyBytesHelper)),
                              FuncSignature::build<void*, void*, const void*, asUINT>()) != Error::kOk) {
            return EmitStatus::Error;
        }
        inv->set_arg(0, dst);
        inv->set_arg(1, src);
        inv->set_arg(2, Imm(static_cast<asUINT>(asBC_WORDARG0(ip)) * 4u));
        cc.mov(ctx.PtrMem(sp), dst);
        ctx.StoreSp(sp);
        cc.jmp(done);
        cc.bind(fail);
        ctx.StoreSp(sp);
        if (!ctx.EmitInternalException(index, ip, TXT_NULL_POINTER_ACCESS)) return EmitStatus::Error;
        cc.bind(done);
        return EmitStatus::Success;
    }

    case asBC_SetListSize:
    case asBC_SetListType: {
        x86::Gp list = cc.new_gp_ptr("list");
        cc.mov(list, ctx.PtrMem(ctx.fp, -asBC_SWORDARG0(ip) * 4));
        cc.mov(x86::dword_ptr(list, static_cast<int32_t>(asBC_DWORDARG(ip))),
               Imm(static_cast<int32_t>(asBC_DWORDARG(ip + 1))));
        return EmitStatus::Success;
    }

    case asBC_PshListElmnt: {
        x86::Gp sp = cc.new_gp_ptr("sp");
        x86::Gp list = cc.new_gp_ptr("list");
        cc.mov(list, ctx.PtrMem(ctx.fp, -asBC_SWORDARG0(ip) * 4));
        ctx.LoadSp(sp);
        cc.sub(sp, static_cast<int32_t>(bc::kPtrSize));
        const int32_t fieldOff = static_cast<int32_t>(asBC_DWORDARG(ip));
        if (fieldOff != 0) cc.add(list, fieldOff);
        cc.mov(ctx.PtrMem(sp), list);
        ctx.StoreSp(sp);
        return EmitStatus::Success;
    }

    default:
        return EmitStatus::Unhandled;
    }
}

} // namespace asjit::codegen::x86be
