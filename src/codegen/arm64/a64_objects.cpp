#include "codegen/arm64/a64_emit_context.h"
#include "codegen/arm64/a64_local_cache.h"
#include "bytecode/helpers/object_helpers.h"

#include <as_objecttype.h>
#include <as_scriptengine.h>
#include <as_scriptfunction.h>
#include <as_texts.h>

namespace asjit::codegen::a64be {

EmitStatus EmitObjects(A64EmitContext& ctx,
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

            a64::Gp srcSlot = cc.new_gp64("refSrcSlot");
            a64::Gp dstSlot = cc.new_gp64("refDstSlot");
            LeaFrame(cc, srcSlot, ctx.fp, srcOff);
            LeaFrame(cc, dstSlot, ctx.fp, dstOff);
            ctx.StoreProgramPointer(copyIp);

            InvokeNode* inv = nullptr;
            if (span == 4) {
                const auto helper = isFunc ? &bc::helpers::MoveScriptFunction : &bc::helpers::MoveScriptObject;
                if (ctx.InvokePtrNoFlush(Out(inv), reinterpret_cast<const void*>(helper),
                                         FuncSignature::build<void, void**, void**>()) != Error::kOk) {
                    return EmitStatus::Error;
                }
                inv->set_arg(0, dstSlot);
                inv->set_arg(1, srcSlot);
            } else {
                a64::Gp srcObj = cc.new_gp64("refSrcObj");
                cc.ldr(srcObj, a64::ptr(srcSlot));
                const auto helper = isFunc ? &bc::helpers::RefCopyScriptFunction : &bc::helpers::RefCopyScriptObject;
                if (ctx.InvokePtrNoFlush(Out(inv), reinterpret_cast<const void*>(helper),
                                         FuncSignature::build<void, void**, void*>()) != Error::kOk) {
                    return EmitStatus::Error;
                }
                inv->set_arg(0, dstSlot);
                inv->set_arg(1, srcObj);
            }
            const auto& last = ctx.fa.decoded.instructions[index + span - 1];
            ctx.StoreProgramPointer(ctx.fa.decoded.bytecode.data() + last.off + last.size);
            return EmitStatus::Success;
        }

        a64::Gp sp = cc.new_gp64("sp");
        a64::Gp val = cc.new_gp64("vptr");
        ctx.LoadSp(sp);
        cc.sub(sp, sp, 8);
        ctx.locals.LoadPtr(asBC_SWORDARG0(ip), val);
        cc.str(val, a64::ptr(sp));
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
        if (ctx.SafeInvokePtr(Out(inv), reinterpret_cast<const void*>(&bc::helpers::AllocScriptObject),
                              FuncSignature::build<int, asSVMRegisters*, asCObjectType*,
                                                   asCScriptFunction*, const asDWORD*>()) != Error::kOk) {
            return EmitStatus::Error;
        }
        a64::Gp res = cc.new_gp32("allocRes");
        inv->set_arg(0, ctx.regs);
        inv->set_arg(1, Imm(reinterpret_cast<intptr_t>(objType)));
        inv->set_arg(2, Imm(reinterpret_cast<intptr_t>(ctor)));
        inv->set_arg(3, Imm(reinterpret_cast<intptr_t>(ip + inst.size)));
        inv->set_ret(0, res);
        cc.cbnz(res, ctx.exitLabel);
        return EmitStatus::Success;
    }

    case asBC_FREE: {
        auto* objType = reinterpret_cast<asCObjectType*>(asBC_PTRARG(ip));
        const bool isScript = objType && (objType->flags & asOBJ_SCRIPT_OBJECT) != 0;
        const bool isFunc   = objType && (objType->flags & asOBJ_FUNCDEF) != 0;
        if (!isScript && !isFunc) {
            return ctx.EmitHelperCall(inst, ip) ? EmitStatus::Success : EmitStatus::Error;
        }

        const int64_t disp = -static_cast<int64_t>(asBC_SWORDARG0(ip)) * 4;
        a64::Gp obj = cc.new_gp64("freeObj");
        Label done = cc.new_label();
        Load64(cc, ctx.fp, disp, obj);
        cc.cbz(obj, done);

        ctx.StoreProgramPointer(ip);
        InvokeNode* inv = nullptr;
        const auto relFn = isFunc ? &bc::helpers::ReleaseScriptFunction : &bc::helpers::ReleaseScriptObject;
        if (ctx.InvokePtrNoFlush(Out(inv), reinterpret_cast<const void*>(relFn),
                                 FuncSignature::build<void, void*>()) != Error::kOk) {
            return EmitStatus::Error;
        }
        inv->set_arg(0, obj);
        StoreZero64(cc, ctx.fp, disp);
        cc.bind(done);
        ctx.StoreProgramPointer(ip + inst.size);
        return EmitStatus::Success;
    }

    case asBC_STOREOBJ: {
        a64::Gp obj = cc.new_gp64("obj");
        Load64(cc, ctx.regs, bc::kRegObjectRegister, obj);
        Store64(cc, ctx.fp, -static_cast<int64_t>(asBC_SWORDARG0(ip)) * 4, obj);
        StoreZero64(cc, ctx.regs, bc::kRegObjectRegister);
        return EmitStatus::Success;
    }

    case asBC_LOADOBJ: {
        const int64_t disp = -static_cast<int64_t>(asBC_SWORDARG0(ip)) * 4;
        a64::Gp obj = cc.new_gp64("obj");
        Load64(cc, ctx.fp, disp, obj);
        StoreZero64(cc, ctx.regs, bc::kRegObjectType);
        Store64(cc, ctx.regs, bc::kRegObjectRegister, obj);
        StoreZero64(cc, ctx.fp, disp);
        return EmitStatus::Success;
    }

    case asBC_GETOBJ:
    case asBC_GETOBJREF:
    case asBC_GETREF: {
        a64::Gp sp = cc.new_gp64("sp");
        a64::Gp slot = cc.new_gp64("slot");
        a64::Gp off = cc.new_gp64("off");
        a64::Gp ea = cc.new_gp64("ea");
        a64::Gp val = cc.new_gp64("val");
        ctx.LoadSp(sp);
        AddImm64(cc, slot, sp, static_cast<int64_t>(asBC_WORDARG0(ip)) * 4);
        cc.ldr(off, a64::ptr(slot));
        cc.lsl(off, off, 2);
        cc.sub(ea, ctx.fp, off);
        if (inst.op == asBC_GETREF) {
            cc.str(ea, a64::ptr(slot));
        } else {
            cc.ldr(val, a64::ptr(ea));
            cc.str(val, a64::ptr(slot));
            if (inst.op == asBC_GETOBJ) {
                cc.str(a64::xzr, a64::ptr(ea));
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
        a64::Gp sp = cc.new_gp64("sp");
        a64::Gp dst = cc.new_gp64("dst");
        a64::Gp src = cc.new_gp64("src");
        ctx.LoadSp(sp);
        if (inst.op == asBC_REFCPY) {
            cc.ldr(dst, a64::ptr(sp));
            cc.add(sp, sp, 8);
            ctx.StoreSp(sp);
        } else {
            LeaFrame(cc, dst, ctx.fp, asBC_SWORDARG0(ip));
        }
        cc.ldr(src, a64::ptr(sp));
        ctx.StoreProgramPointer(ip);

        InvokeNode* inv = nullptr;
        const auto fn = isFunc ? &bc::helpers::RefCopyScriptFunction : &bc::helpers::RefCopyScriptObject;
        if (ctx.InvokePtrNoFlush(Out(inv), reinterpret_cast<const void*>(fn),
                                 FuncSignature::build<void, void**, void*>()) != Error::kOk) {
            return EmitStatus::Error;
        }
        inv->set_arg(0, dst);
        inv->set_arg(1, src);
        ctx.StoreProgramPointer(ip + inst.size);
        return EmitStatus::Success;
    }

    case asBC_Cast: {
        auto* targetType = ctx.engine->GetObjectTypeFromTypeId(static_cast<int>(asBC_DWORDARG(ip)));
        if (!targetType || !(targetType->flags & asOBJ_SCRIPT_OBJECT)) {
            return EmitStatus::Unhandled;
        }
        a64::Gp sp = cc.new_gp64("castSp");
        a64::Gp slot = cc.new_gp64("castSlot");
        a64::Gp obj = cc.new_gp64("castObj");
        Label done = cc.new_label();
        ctx.LoadSp(sp);
        cc.ldr(slot, a64::ptr(sp));
        cc.cbz(slot, done);
        cc.ldr(obj, a64::ptr(slot));
        cc.cbz(obj, done);

        InvokeNode* inv = nullptr;
        if (ctx.InvokePtrNoFlush(Out(inv), reinterpret_cast<const void*>(&bc::helpers::TryScriptObjectCast),
                                 FuncSignature::build<bool, void*, asCObjectType*>()) != Error::kOk) {
            return EmitStatus::Error;
        }
        a64::Gp ok = cc.new_gp32("castOk");
        inv->set_arg(0, obj);
        inv->set_arg(1, Imm(reinterpret_cast<intptr_t>(targetType)));
        inv->set_ret(0, ok);
        cc.uxtb(ok, ok);
        cc.cbz(ok, done);
        StoreZero64(cc, ctx.regs, bc::kRegObjectType);
        Store64(cc, ctx.regs, bc::kRegObjectRegister, obj);

        cc.bind(done);
        cc.add(sp, sp, 8);
        ctx.StoreSp(sp);
        ctx.StoreProgramPointer(ip + inst.size);
        return EmitStatus::Success;
    }

    case asBC_CHKREF: {
        a64::Gp sp = cc.new_gp64("sp");
        a64::Gp addr = cc.new_gp64("addr");
        Label ok = cc.new_label();
        ctx.LoadSp(sp);
        cc.ldr(addr, a64::ptr(sp));
        cc.cbnz(addr, ok);
        if (!ctx.EmitInternalException(index, ip, TXT_NULL_POINTER_ACCESS)) return EmitStatus::Error;
        cc.bind(ok);
        return EmitStatus::Success;
    }

    case asBC_ChkRefS: {
        a64::Gp sp = cc.new_gp64("sp");
        a64::Gp addr = cc.new_gp64("addr");
        a64::Gp obj = cc.new_gp64("obj");
        Label fail = cc.new_label(), ok = cc.new_label();
        ctx.LoadSp(sp);
        cc.ldr(addr, a64::ptr(sp));
        cc.cbz(addr, fail);
        cc.ldr(obj, a64::ptr(addr));
        cc.cbnz(obj, ok);
        cc.bind(fail);
        if (!ctx.EmitInternalException(index, ip, TXT_NULL_POINTER_ACCESS)) return EmitStatus::Error;
        cc.bind(ok);
        return EmitStatus::Success;
    }

    case asBC_ChkNullS: {
        a64::Gp sp = cc.new_gp64("sp");
        a64::Gp val = cc.new_gp64("val");
        Label ok = cc.new_label();
        ctx.LoadSp(sp);
        Load64(cc, sp, static_cast<int64_t>(asBC_WORDARG0(ip)) * 4, val);
        cc.cbnz(val, ok);
        if (!ctx.EmitInternalException(index, ip, TXT_NULL_POINTER_ACCESS)) return EmitStatus::Error;
        cc.bind(ok);
        return EmitStatus::Success;
    }

    case asBC_COPY: {
        a64::Gp sp = cc.new_gp64("sp");
        a64::Gp dst = cc.new_gp64("dst");
        a64::Gp src = cc.new_gp64("src");
        Label fail = cc.new_label(), done = cc.new_label();
        ctx.LoadSp(sp);
        cc.ldr(dst, a64::ptr(sp));
        cc.add(sp, sp, 8);
        cc.ldr(src, a64::ptr(sp));
        cc.cbz(dst, fail);
        cc.cbz(src, fail);
        InvokeNode* inv = nullptr;
        if (ctx.InvokePtrNoFlush(Out(inv), reinterpret_cast<const void*>(&bc::helpers::CopyBytesHelper),
                                 FuncSignature::build<void*, void*, const void*, asUINT>()) != Error::kOk) {
            return EmitStatus::Error;
        }
        inv->set_arg(0, dst);
        inv->set_arg(1, src);
        inv->set_arg(2, Imm(static_cast<asUINT>(asBC_WORDARG0(ip)) * 4u));
        cc.str(dst, a64::ptr(sp));
        ctx.StoreSp(sp);
        cc.b(done);
        cc.bind(fail);
        ctx.StoreSp(sp);
        if (!ctx.EmitInternalException(index, ip, TXT_NULL_POINTER_ACCESS)) return EmitStatus::Error;
        cc.bind(done);
        return EmitStatus::Success;
    }

    case asBC_SetListSize:
    case asBC_SetListType: {
        a64::Gp list = cc.new_gp64("list");
        a64::Gp val = cc.new_gp32("listVal");
        Load64(cc, ctx.fp, -static_cast<int64_t>(asBC_SWORDARG0(ip)) * 4, list);
        cc.mov(val, Imm(static_cast<uint32_t>(asBC_DWORDARG(ip + 1))));
        Store32(cc, list, static_cast<int64_t>(asBC_DWORDARG(ip)), val);
        return EmitStatus::Success;
    }

    case asBC_PshListElmnt: {
        a64::Gp sp = cc.new_gp64("sp");
        a64::Gp list = cc.new_gp64("list");
        Load64(cc, ctx.fp, -static_cast<int64_t>(asBC_SWORDARG0(ip)) * 4, list);
        ctx.LoadSp(sp);
        cc.sub(sp, sp, 8);
        const int64_t fieldOff = static_cast<int64_t>(asBC_DWORDARG(ip));
        if (fieldOff != 0) AddImm64(cc, list, list, fieldOff);
        cc.str(list, a64::ptr(sp));
        ctx.StoreSp(sp);
        return EmitStatus::Success;
    }

    default:
        return EmitStatus::Unhandled;
    }
}

} // namespace asjit::codegen::a64be
