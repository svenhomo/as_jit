#pragma once

#include <angelscript.h>

#include <cstdint>

namespace asjit::bc {

[[nodiscard]] inline int BcSize(asEBCInstr op) noexcept {
    if (static_cast<uint32_t>(op) >= static_cast<uint32_t>(asBC_MAXBYTECODE)) {
        return 0;
    }
    return asBCTypeSize[asBCInfo[op].type];
}

[[nodiscard]] constexpr bool IsConditionalBranch(asEBCInstr op) noexcept {
    switch (op) {
    case asBC_JZ:
    case asBC_JNZ:
    case asBC_JS:
    case asBC_JNS:
    case asBC_JP:
    case asBC_JNP:
    case asBC_JLowZ:
    case asBC_JLowNZ:
        return true;
    default:
        return false;
    }
}

[[nodiscard]] constexpr bool IsAnyBranch(asEBCInstr op) noexcept {
    return op == asBC_JMP || IsConditionalBranch(op);
}

[[nodiscard]] constexpr bool IsCallBoundary(asEBCInstr op) noexcept {
    switch (op) {
    case asBC_CALL:
    case asBC_CALLSYS:
    case asBC_CALLBND:
    case asBC_CALLINTF:
    case asBC_CallPtr:
    case asBC_Thiscall1:
    case asBC_ALLOC:
    case asBC_FREE:
    case asBC_REFCPY:
    case asBC_RefCpyV:
    case asBC_Cast:
    case asBC_SUSPEND:
        return true;
    default:
        return false;
    }
}

[[nodiscard]] constexpr bool AddressTakesLocal(asEBCInstr op) noexcept {
    switch (op) {
    case asBC_PSF:
    case asBC_LDV:
    case asBC_LoadVObjR:
    case asBC_VAR:
        return true;
    default:
        return false;
    }
}

[[nodiscard]] constexpr bool WritesValueRegister(asEBCInstr op) noexcept {
    switch (op) {
    case asBC_LdGRdR4:
    case asBC_CMPd:
    case asBC_CMPu:
    case asBC_CMPf:
    case asBC_CMPi:
    case asBC_CMPIi:
    case asBC_CMPIf:
    case asBC_CMPIu:
    case asBC_PopRPtr:
    case asBC_CpyVtoR4:
    case asBC_CpyVtoR8:
    case asBC_LDG:
    case asBC_LDV:
    case asBC_CmpPtr:
    case asBC_CMPi64:
    case asBC_CMPu64:
    case asBC_LoadThisR:
    case asBC_LoadRObjR:
    case asBC_LoadVObjR:
    case asBC_Thiscall1:
    case asBC_TZ:
    case asBC_TNZ:
    case asBC_TS:
    case asBC_TNS:
    case asBC_TP:
    case asBC_TNP:
    case asBC_ClrHi:
        return true;
    default:
        return false;
    }
}

[[nodiscard]] constexpr bool ReadsValueRegister(asEBCInstr op) noexcept {
    switch (op) {
    case asBC_CpyRtoV4:
    case asBC_CpyRtoV8:
    case asBC_RDR1:
    case asBC_RDR2:
    case asBC_RDR4:
    case asBC_RDR8:
    case asBC_WRTV1:
    case asBC_WRTV2:
    case asBC_WRTV4:
    case asBC_WRTV8:
    case asBC_INCi:
    case asBC_DECi:
    case asBC_INCf:
    case asBC_DECf:
    case asBC_INCd:
    case asBC_DECd:
    case asBC_INCi16:
    case asBC_DECi16:
    case asBC_INCi8:
    case asBC_DECi8:
    case asBC_INCi64:
    case asBC_DECi64:
    case asBC_PshRPtr:
    case asBC_TZ:
    case asBC_TNZ:
    case asBC_TS:
    case asBC_TNS:
    case asBC_TP:
    case asBC_TNP:
    case asBC_ClrHi:
    case asBC_JZ:
    case asBC_JNZ:
    case asBC_JS:
    case asBC_JNS:
    case asBC_JP:
    case asBC_JNP:
    case asBC_JLowZ:
    case asBC_JLowNZ:
        return true;
    default:
        return false;
    }
}

[[nodiscard]] constexpr bool ReadsValueRegisterPointerOrLow(asEBCInstr op) noexcept {
    switch (op) {
    case asBC_CpyRtoV4:
    case asBC_RDR1:
    case asBC_RDR2:
    case asBC_RDR4:
    case asBC_RDR8:
    case asBC_WRTV1:
    case asBC_WRTV2:
    case asBC_WRTV4:
    case asBC_WRTV8:
    case asBC_INCi:
    case asBC_DECi:
    case asBC_INCf:
    case asBC_DECf:
    case asBC_INCd:
    case asBC_DECd:
    case asBC_INCi16:
    case asBC_DECi16:
    case asBC_INCi8:
    case asBC_DECi8:
    case asBC_INCi64:
    case asBC_DECi64:
    case asBC_PshRPtr:
        return true;
    default:
        return false;
    }
}

[[nodiscard]] constexpr bool PreservesValueRegister(asEBCInstr op) noexcept {
    switch (op) {
    case asBC_PopPtr:
    case asBC_PshGPtr:
    case asBC_PshC4:
    case asBC_PshV4:
    case asBC_PSF:
    case asBC_SwapPtr:
    case asBC_NOT:
    case asBC_PshG4:
    case asBC_NEGi:
    case asBC_NEGf:
    case asBC_NEGd:
    case asBC_IncVi:
    case asBC_DecVi:
    case asBC_BNOT:
    case asBC_BAND:
    case asBC_BOR:
    case asBC_BXOR:
    case asBC_BSLL:
    case asBC_BSRL:
    case asBC_BSRA:
    case asBC_PshC8:
    case asBC_PshVPtr:
    case asBC_SetV4:
    case asBC_SetV8:
    case asBC_SetV1:
    case asBC_SetV2:
    case asBC_CpyVtoV4:
    case asBC_CpyVtoV8:
    case asBC_CpyRtoV4:
    case asBC_CpyRtoV8:
    case asBC_CpyVtoG4:
    case asBC_CpyGtoV4:
    case asBC_iTOf:
    case asBC_fTOi:
    case asBC_uTOf:
    case asBC_fTOu:
    case asBC_sbTOi:
    case asBC_swTOi:
    case asBC_ubTOi:
    case asBC_uwTOi:
    case asBC_dTOi:
    case asBC_dTOu:
    case asBC_dTOf:
    case asBC_iTOd:
    case asBC_uTOd:
    case asBC_fTOd:
    case asBC_ADDi:
    case asBC_SUBi:
    case asBC_MULi:
    case asBC_ADDf:
    case asBC_SUBf:
    case asBC_MULf:
    case asBC_ADDd:
    case asBC_SUBd:
    case asBC_MULd:
    case asBC_ADDIi:
    case asBC_SUBIi:
    case asBC_MULIi:
    case asBC_ADDIf:
    case asBC_SUBIf:
    case asBC_MULIf:
    case asBC_SetG4:
    case asBC_iTOb:
    case asBC_iTOw:
    case asBC_i64TOi:
    case asBC_uTOi64:
    case asBC_iTOi64:
    case asBC_NEGi64:
    case asBC_BNOT64:
    case asBC_ADDi64:
    case asBC_SUBi64:
    case asBC_MULi64:
    case asBC_BAND64:
    case asBC_BOR64:
    case asBC_BXOR64:
    case asBC_BSLL64:
    case asBC_BSRL64:
    case asBC_BSRA64:
    case asBC_PshV8:
    case asBC_JitEntry:
    case asBC_PshNull:
    case asBC_ClrVPtr:
    case asBC_OBJTYPE:
    case asBC_TYPEID:
    case asBC_FuncPtr:
    case asBC_LOADOBJ:
    case asBC_STOREOBJ:
    case asBC_INCi:
    case asBC_DECi:
    case asBC_INCi8:
    case asBC_DECi8:
    case asBC_INCi16:
    case asBC_DECi16:
    case asBC_INCi64:
    case asBC_DECi64:
    case asBC_INCf:
    case asBC_DECf:
    case asBC_INCd:
    case asBC_DECd:
        return true;
    default:
        return false;
    }
}

[[nodiscard]] constexpr bool IsDirectFloatOp(asEBCInstr op) noexcept {
    switch (op) {
    case asBC_ADDf:
    case asBC_SUBf:
    case asBC_MULf:
    case asBC_DIVf:
    case asBC_MODf:
    case asBC_ADDIf:
    case asBC_SUBIf:
    case asBC_MULIf:
    case asBC_NEGf:
    case asBC_CMPf:
    case asBC_CMPIf:
        return true;
    default:
        return false;
    }
}

[[nodiscard]] constexpr bool IsDirectDoubleOp(asEBCInstr op) noexcept {
    switch (op) {
    case asBC_ADDd:
    case asBC_SUBd:
    case asBC_MULd:
    case asBC_DIVd:
    case asBC_MODd:
    case asBC_NEGd:
    case asBC_CMPd:
        return true;
    default:
        return false;
    }
}

} // namespace asjit::bc
