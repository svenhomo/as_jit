#include "analysis/inline_planner.h"
#include "bytecode/bc_traits.h"
#include "bytecode/helpers/runtime_helpers.h"

#include <as_objecttype.h>
#include <as_scriptengine.h>
#include <as_scriptfunction.h>

namespace asjit::analysis {

namespace {

bool IsSimpleConstructor(asCScriptFunction* fn) noexcept {
    if (!fn || fn->funcType != asFUNC_SCRIPT || !fn->scriptData || !fn->objectType ||
        fn->DoesReturnOnStack() ||
        fn->scriptData->tryCatchInfo.GetLength() != 0 ||
        fn->scriptData->variableSpace > 64) {
        return false;
    }
    asUINT len = 0;
    asDWORD* bc = fn->GetByteCode(&len);
    if (!bc || len == 0) return false;

    bool sawRet = false;
    uint32_t ops = 0;
    for (asUINT off = 0; off < len;) {
        const asDWORD* ip = bc + off;
        const auto op = static_cast<asEBCInstr>(*ip & 0xFFu);
        const int sz = bc::BcSize(op);
        if (sz <= 0 || sawRet || ++ops > 32) return false;
        switch (op) {
        case asBC_JitEntry:
        case asBC_SetV1:
        case asBC_SetV2:
        case asBC_SetV4:
        case asBC_SetV8:
        case asBC_CpyVtoV4:
        case asBC_CpyVtoV8:
        case asBC_LoadThisR:
        case asBC_WRTV1:
        case asBC_WRTV2:
        case asBC_WRTV4:
        case asBC_WRTV8:
        case asBC_LoadRObjR:
        case asBC_RDR4:
        case asBC_RDR8:
        case asBC_ADDIi:
            break;
        case asBC_RET:
            if (asBC_WORDARG0(ip) != fn->GetSpaceNeededForArguments() + AS_PTR_SIZE) {
                return false;
            }
            sawRet = true;
            break;
        default:
            return false;
        }
        off += static_cast<asUINT>(sz);
    }
    return sawRet;
}

bool DecodeSimpleFactory(asCScriptEngine* engine, asCScriptFunction* factory, SimpleFactoryInfo& out) {
    if (!factory || !factory->scriptData || factory->objectType || factory->DoesReturnOnStack()) {
        return false;
    }
    asUINT len = 0;
    asDWORD* bc = factory->GetByteCode(&len);
    if (!bc || len == 0) return false;

    std::vector<const asDWORD*> ops;
    for (asUINT off = 0; off < len;) {
        const auto op = static_cast<asEBCInstr>(bc[off] & 0xFFu);
        const int sz = bc::BcSize(op);
        if (sz <= 0) return false;
        if (op != asBC_JitEntry) ops.push_back(bc + off);
        off += static_cast<asUINT>(sz);
    }

    if (ops.size() < 4 ||
        (*ops.front() & 0xFFu) != asBC_PSF ||
        (*ops[ops.size() - 3] & 0xFFu) != asBC_ALLOC ||
        (*ops[ops.size() - 2] & 0xFFu) != asBC_LOADOBJ ||
        (*ops.back() & 0xFFu) != asBC_RET) {
        return false;
    }

    const int localOff = asBC_SWORDARG0(ops.front());
    if (asBC_SWORDARG0(ops[ops.size() - 2]) != localOff) return false;

    int pushedDwords = 0;
    for (size_t i = 1; i + 3 < ops.size(); ++i) {
        const auto op = static_cast<asEBCInstr>(*ops[i] & 0xFFu);
        if (op == asBC_PshV4)        pushedDwords += 1;
        else if (op == asBC_PshVPtr) pushedDwords += AS_PTR_SIZE;
        else if (op == asBC_PshV8)   pushedDwords += 2;
        else return false;
    }

    const int argDwords = factory->GetSpaceNeededForArguments();
    if (pushedDwords != argDwords || asBC_WORDARG0(ops.back()) != argDwords) {
        return false;
    }

    const asDWORD* allocIp = ops[ops.size() - 3];
    auto* objType = reinterpret_cast<asCObjectType*>(asBC_PTRARG(allocIp));
    if (!objType || !(objType->flags & asOBJ_SCRIPT_OBJECT)) return false;

    int ctorId = -1;
    for (asUINT i = 0; i < objType->beh.factories.GetLength(); ++i) {
        if (objType->beh.factories[i] == factory->id) {
            ctorId = objType->beh.constructors[i];
            break;
        }
    }
    if (ctorId < 0) return false;

    asCScriptFunction* ctor = engine->scriptFunctions[ctorId];
    if (!ctor || ctor->GetSpaceNeededForArguments() != argDwords || !IsSimpleConstructor(ctor)) {
        return false;
    }

    out.objectType = objType;
    out.constructor = ctor;
    return true;
}

bool IsInlineableOp(asEBCInstr op) noexcept {
    switch (op) {
    case asBC_JitEntry:
    case asBC_SetV1:
    case asBC_SetV2:
    case asBC_SetV4:
    case asBC_SetV8:
    case asBC_CpyVtoV4:
    case asBC_CpyVtoV8:
    case asBC_CpyVtoR4:
    case asBC_CpyVtoR8:
    case asBC_CpyRtoV4:
    case asBC_CpyRtoV8:
    case asBC_CpyVtoG4:
    case asBC_CpyGtoV4:
    case asBC_LoadThisR:
    case asBC_LoadRObjR:
    case asBC_LoadVObjR:
    case asBC_RDR4:
    case asBC_RDR8:
    case asBC_WRTV4:
    case asBC_WRTV8:
    case asBC_INCi:
    case asBC_DECi:
    case asBC_ADDi:
    case asBC_SUBi:
    case asBC_MULi:
    case asBC_ADDIi:
    case asBC_SUBIi:
    case asBC_MULIi:
    case asBC_NEGi:
    case asBC_BNOT:
    case asBC_NOT:
    case asBC_BAND:
    case asBC_BOR:
    case asBC_BXOR:
    case asBC_BSLL:
    case asBC_BSRL:
    case asBC_BSRA:
    case asBC_IncVi:
    case asBC_DecVi:
    case asBC_ADDf:
    case asBC_SUBf:
    case asBC_MULf:
    case asBC_ADDIf:
    case asBC_SUBIf:
    case asBC_MULIf:
    case asBC_ADDd:
    case asBC_SUBd:
    case asBC_MULd:
    case asBC_iTOf:
    case asBC_fTOi:
    case asBC_iTOd:
    case asBC_dTOi:
    case asBC_fTOd:
    case asBC_dTOf:
    case asBC_CMPi:
    case asBC_CMPIi:
    case asBC_CMPu:
    case asBC_CMPIu:
    case asBC_TZ:
    case asBC_TNZ:
    case asBC_TS:
    case asBC_TNS:
    case asBC_TP:
    case asBC_TNP:
    case asBC_JMP:
    case asBC_JZ:
    case asBC_JNZ:
    case asBC_JS:
    case asBC_JNS:
    case asBC_JP:
    case asBC_JNP:
    case asBC_JLowZ:
    case asBC_JLowNZ:
    case asBC_SUSPEND:
    case asBC_RET:
        return true;
    default:
        return false;
    }
}

bool DecodeInlineBody(asCScriptFunction* fn, InlineBody& out, int depth = 0) {
    if (!fn || fn->funcType != asFUNC_SCRIPT || !fn->scriptData ||
        fn->DoesReturnOnStack() ||
        fn->scriptData->tryCatchInfo.GetLength() != 0 ||
        fn->scriptData->objVariableInfo.GetLength() != 0 ||
        fn->scriptData->variableSpace > 32) {
        return false;
    }
    asUINT len = 0;
    asDWORD* bc = fn->GetByteCode(&len);
    if (!bc || len == 0) return false;

    out = InlineBody{};
    out.target = fn;
    out.indexOfOffset.assign(len, -1);

    for (asUINT off = 0; off < len;) {
        const asDWORD* ip = bc + off;
        const auto op = static_cast<asEBCInstr>(*ip & 0xFFu);
        const int sz = bc::BcSize(op);
        if (sz <= 0 || !IsInlineableOp(op) || out.instructions.size() >= 48) {
            return false;
        }
        out.indexOfOffset[off] = static_cast<int32_t>(out.instructions.size());
        out.instructions.push_back(ip);
        out.factories.push_back(SimpleFactoryInfo{});
        out.nestedCalls.push_back(InlineBody{});

        if (op == asBC_RET) {
            const int32_t retDwords = asBC_WORDARG0(ip);
            if (out.returnDwords >= 0 && out.returnDwords != retDwords) {
                return false;
            }
            out.returnDwords = retDwords;
        }
        off += static_cast<asUINT>(sz);
        if (off > len) return false;
    }

    const int32_t expectedRet = fn->GetSpaceNeededForArguments() +
                                (fn->objectType ? AS_PTR_SIZE : 0) +
                                (fn->DoesReturnOnStack() ? AS_PTR_SIZE : 0);
    if (out.returnDwords != expectedRet) return false;

    // Validate all internal branch targets
    for (const asDWORD* ip : out.instructions) {
        const auto op = static_cast<asEBCInstr>(*ip & 0xFFu);
        if (!bc::IsAnyBranch(op)) continue;
        const int64_t targetOff = static_cast<int64_t>(ip - bc) + 2 + asBC_INTARG(ip);
        if (targetOff < 0 || targetOff >= static_cast<int64_t>(len) ||
            out.indexOfOffset[static_cast<size_t>(targetOff)] < 0) {
            return false;
        }
    }

    (void)depth;
    return true;
}

} // namespace

void PlanInlinesAndDevirt(asCScriptEngine* engine,
                          asCScriptFunction* fn,
                          const bc::DecodedFunction& decoded,
                          const hotspot::ProfileSnapshot* profile,
                          const JitConfig& config,
                          InlinePlan& out) {
    const size_t n = decoded.instructions.size();
    out.sites.assign(n, CallSitePlan{});
    if (!engine || !fn) return;

    for (size_t i = 0; i < n; ++i) {
        const auto& inst = decoded.instructions[i];
        const asDWORD* ip = decoded.IpOf(i);

        if (inst.op == asBC_ALLOC && config.enableInlining) {
            auto* objType = reinterpret_cast<asCObjectType*>(asBC_PTRARG(ip));
            const int ctorId = asBC_INTARG(ip + AS_PTR_SIZE);
            if (objType && (objType->flags & asOBJ_SCRIPT_OBJECT) && ctorId >= 0) {
                asCScriptFunction* ctor = engine->scriptFunctions[ctorId];
                if (IsSimpleConstructor(ctor)) {
                    out.sites[i].kind = CallSitePlanKind::SimpleAllocCtor;
                    out.sites[i].factory = SimpleFactoryInfo{.objectType = objType, .constructor = ctor};
                }
            }
        } else if (inst.op == asBC_CALL && config.enableInlining) {
            const int targetId = asBC_INTARG(ip);
            asCScriptFunction* target = engine->scriptFunctions[targetId];
            if (!target || target == fn) continue;

            SimpleFactoryInfo factory;
            if (DecodeSimpleFactory(engine, target, factory)) {
                out.sites[i].kind = CallSitePlanKind::SimpleFactory;
                out.sites[i].target = target;
                out.sites[i].factory = factory;
                continue;
            }
            InlineBody body;
            if (DecodeInlineBody(target, body)) {
                out.sites[i].kind = CallSitePlanKind::DirectInline;
                out.sites[i].target = target;
                out.sites[i].body = std::move(body);
            }
        } else if (inst.op == asBC_CALLINTF && config.enablePgoDevirt) {
            auto* decl = engine->GetScriptFunction(asBC_INTARG(ip));
            if (!decl) continue;

            asCScriptFunction* monoTarget = nullptr;
            int32_t vSlot = -1;

            if (profile) {
                if (const auto* cs = profile->FindCallSite(static_cast<uint32_t>(i));
                    cs && cs->state == hotspot::IcState::Monomorphic && cs->hits >= 4 && cs->monoTarget) {
                    monoTarget = static_cast<asCScriptFunction*>(cs->monoTarget);
                    if (decl->funcType == asFUNC_VIRTUAL) {
                        vSlot = decl->vfTableIdx;
                    }
                }
            } else if (decl->funcType == asFUNC_VIRTUAL && decl->objectType &&
                       decl->vfTableIdx >= 0 &&
                       static_cast<asUINT>(decl->vfTableIdx) < decl->objectType->virtualFunctionTable.GetLength()) {
                // Static monomorphic hint when in EagerOpt mode without Tier 1 profile
                monoTarget = decl->objectType->virtualFunctionTable[decl->vfTableIdx];
                vSlot = decl->vfTableIdx;
            }

            if (monoTarget && monoTarget != fn && monoTarget->funcType == asFUNC_SCRIPT) {
                InlineBody body;
                if (config.enableInlining && DecodeInlineBody(monoTarget, body)) {
                    out.sites[i].kind = CallSitePlanKind::VirtualDevirtInline;
                    out.sites[i].target = monoTarget;
                    out.sites[i].virtualSlot = vSlot;
                    out.sites[i].body = std::move(body);
                } else {
                    out.sites[i].kind = CallSitePlanKind::VirtualDevirtDirect;
                    out.sites[i].target = monoTarget;
                    out.sites[i].virtualSlot = vSlot;
                }
            }
        } else if (inst.op == asBC_CallPtr && config.enablePgoDevirt) {
            if (profile) {
                if (const auto* cs = profile->FindCallSite(static_cast<uint32_t>(i));
                    cs && cs->state == hotspot::IcState::Monomorphic && cs->hits >= 4 && cs->monoTarget) {
                    auto* cand = static_cast<asCScriptFunction*>(cs->monoTarget);
                    if (cand && cand != fn && cand->funcType == asFUNC_SCRIPT) {
                        InlineBody body;
                        if (config.enableInlining && DecodeInlineBody(cand, body)) {
                            out.sites[i].kind = CallSitePlanKind::IndirectDevirtInline;
                            out.sites[i].target = cand;
                            out.sites[i].body = std::move(body);
                        } else {
                            out.sites[i].kind = CallSitePlanKind::IndirectDevirtDirect;
                            out.sites[i].target = cand;
                            out.sites[i].body = InlineBody{};
                        }
                    } else if (cand && cand->funcType == asFUNC_SYSTEM &&
                               bc::helpers::GetFastSysHelper(cand) != nullptr) {
                        out.sites[i].kind = CallSitePlanKind::IndirectDevirtFastSys;
                        out.sites[i].target = cand;
                    }
                }
            }
        }
    }
}

} // namespace asjit::analysis
