#pragma once

#include <angelscript.h>

namespace asjit::bc::helpers {

// Stack helpers
int BcPopPtr(asSVMRegisters* regs, const asDWORD* bc);
int BcPshGPtr(asSVMRegisters* regs, const asDWORD* bc);
int BcPshC4(asSVMRegisters* regs, const asDWORD* bc);
int BcPshV4(asSVMRegisters* regs, const asDWORD* bc);
int BcPSF(asSVMRegisters* regs, const asDWORD* bc);
int BcSwapPtr(asSVMRegisters* regs, const asDWORD* bc);
int BcPshG4(asSVMRegisters* regs, const asDWORD* bc);
int BcPshC8(asSVMRegisters* regs, const asDWORD* bc);
int BcPshVPtr(asSVMRegisters* regs, const asDWORD* bc);
int BcRdsPtr(asSVMRegisters* regs, const asDWORD* bc);
int BcPopRPtr(asSVMRegisters* regs, const asDWORD* bc);
int BcPshRPtr(asSVMRegisters* regs, const asDWORD* bc);
int BcStr(asSVMRegisters* regs, const asDWORD* bc);
int BcAddSi(asSVMRegisters* regs, const asDWORD* bc);
int BcPga(asSVMRegisters* regs, const asDWORD* bc);
int BcVar(asSVMRegisters* regs, const asDWORD* bc);
int BcPshV8(asSVMRegisters* regs, const asDWORD* bc);
int BcPshNull(asSVMRegisters* regs, const asDWORD* bc);
int BcObjType(asSVMRegisters* regs, const asDWORD* bc);
int BcTypeId(asSVMRegisters* regs, const asDWORD* bc);
int BcFuncPtr(asSVMRegisters* regs, const asDWORD* bc);

// Memory helpers
int BcLdGRdR4(asSVMRegisters* regs, const asDWORD* bc);
int BcCopy(asSVMRegisters* regs, const asDWORD* bc);
int BcSetV1(asSVMRegisters* regs, const asDWORD* bc);
int BcSetV2(asSVMRegisters* regs, const asDWORD* bc);
int BcSetV4(asSVMRegisters* regs, const asDWORD* bc);
int BcSetV8(asSVMRegisters* regs, const asDWORD* bc);
int BcSetG4(asSVMRegisters* regs, const asDWORD* bc);
int BcCpyVtoV4(asSVMRegisters* regs, const asDWORD* bc);
int BcCpyVtoV8(asSVMRegisters* regs, const asDWORD* bc);
int BcCpyVtoR4(asSVMRegisters* regs, const asDWORD* bc);
int BcCpyVtoR8(asSVMRegisters* regs, const asDWORD* bc);
int BcCpyVtoG4(asSVMRegisters* regs, const asDWORD* bc);
int BcCpyRtoV4(asSVMRegisters* regs, const asDWORD* bc);
int BcCpyRtoV8(asSVMRegisters* regs, const asDWORD* bc);
int BcCpyGtoV4(asSVMRegisters* regs, const asDWORD* bc);
int BcWrtV1(asSVMRegisters* regs, const asDWORD* bc);
int BcWrtV2(asSVMRegisters* regs, const asDWORD* bc);
int BcWrtV4(asSVMRegisters* regs, const asDWORD* bc);
int BcWrtV8(asSVMRegisters* regs, const asDWORD* bc);
int BcRdr1(asSVMRegisters* regs, const asDWORD* bc);
int BcRdr2(asSVMRegisters* regs, const asDWORD* bc);
int BcRdr4(asSVMRegisters* regs, const asDWORD* bc);
int BcRdr8(asSVMRegisters* regs, const asDWORD* bc);
int BcLdg(asSVMRegisters* regs, const asDWORD* bc);
int BcLdv(asSVMRegisters* regs, const asDWORD* bc);
int BcClrVPtr(asSVMRegisters* regs, const asDWORD* bc);
int BcLoadThisR(asSVMRegisters* regs, const asDWORD* bc);
int BcLoadRObjR(asSVMRegisters* regs, const asDWORD* bc);
int BcLoadVObjR(asSVMRegisters* regs, const asDWORD* bc);

// Comparison & Test helpers
int BcTz(asSVMRegisters* regs, const asDWORD* bc);
int BcTnz(asSVMRegisters* regs, const asDWORD* bc);
int BcTs(asSVMRegisters* regs, const asDWORD* bc);
int BcTns(asSVMRegisters* regs, const asDWORD* bc);
int BcTp(asSVMRegisters* regs, const asDWORD* bc);
int BcTnp(asSVMRegisters* regs, const asDWORD* bc);
int BcCmpd(asSVMRegisters* regs, const asDWORD* bc);
int BcCmpu(asSVMRegisters* regs, const asDWORD* bc);
int BcCmpf(asSVMRegisters* regs, const asDWORD* bc);
int BcCmpi(asSVMRegisters* regs, const asDWORD* bc);
int BcCmpIi(asSVMRegisters* regs, const asDWORD* bc);
int BcCmpIf(asSVMRegisters* regs, const asDWORD* bc);
int BcCmpIu(asSVMRegisters* regs, const asDWORD* bc);
int BcCmpPtr(asSVMRegisters* regs, const asDWORD* bc);
int BcCmpi64(asSVMRegisters* regs, const asDWORD* bc);
int BcCmpu64(asSVMRegisters* regs, const asDWORD* bc);
int BcClrHi(asSVMRegisters* regs, const asDWORD* bc);

// Numeric 32-bit helpers
int BcNot(asSVMRegisters* regs, const asDWORD* bc);
int BcNegi(asSVMRegisters* regs, const asDWORD* bc);
int BcInci16(asSVMRegisters* regs, const asDWORD* bc);
int BcInci8(asSVMRegisters* regs, const asDWORD* bc);
int BcDeci16(asSVMRegisters* regs, const asDWORD* bc);
int BcDeci8(asSVMRegisters* regs, const asDWORD* bc);
int BcInci(asSVMRegisters* regs, const asDWORD* bc);
int BcDeci(asSVMRegisters* regs, const asDWORD* bc);
int BcIncVi(asSVMRegisters* regs, const asDWORD* bc);
int BcDecVi(asSVMRegisters* regs, const asDWORD* bc);
int BcBnot(asSVMRegisters* regs, const asDWORD* bc);
int BcBand(asSVMRegisters* regs, const asDWORD* bc);
int BcBor(asSVMRegisters* regs, const asDWORD* bc);
int BcBxor(asSVMRegisters* regs, const asDWORD* bc);
int BcBsll(asSVMRegisters* regs, const asDWORD* bc);
int BcBsrl(asSVMRegisters* regs, const asDWORD* bc);
int BcBsra(asSVMRegisters* regs, const asDWORD* bc);
int BcSbtoi(asSVMRegisters* regs, const asDWORD* bc);
int BcSwtoi(asSVMRegisters* regs, const asDWORD* bc);
int BcUbtoi(asSVMRegisters* regs, const asDWORD* bc);
int BcUwtoi(asSVMRegisters* regs, const asDWORD* bc);
int BcItob(asSVMRegisters* regs, const asDWORD* bc);
int BcItow(asSVMRegisters* regs, const asDWORD* bc);
int BcAddi(asSVMRegisters* regs, const asDWORD* bc);
int BcSubi(asSVMRegisters* regs, const asDWORD* bc);
int BcMuli(asSVMRegisters* regs, const asDWORD* bc);
int BcDivi(asSVMRegisters* regs, const asDWORD* bc);
int BcModi(asSVMRegisters* regs, const asDWORD* bc);
int BcDivu(asSVMRegisters* regs, const asDWORD* bc);
int BcModu(asSVMRegisters* regs, const asDWORD* bc);
int BcAddIi(asSVMRegisters* regs, const asDWORD* bc);
int BcSubIi(asSVMRegisters* regs, const asDWORD* bc);
int BcMulIi(asSVMRegisters* regs, const asDWORD* bc);

// Numeric 64-bit helpers
int BcI64toi(asSVMRegisters* regs, const asDWORD* bc);
int BcUtoi64(asSVMRegisters* regs, const asDWORD* bc);
int BcItoi64(asSVMRegisters* regs, const asDWORD* bc);
int BcNegi64(asSVMRegisters* regs, const asDWORD* bc);
int BcInci64(asSVMRegisters* regs, const asDWORD* bc);
int BcDeci64(asSVMRegisters* regs, const asDWORD* bc);
int BcBnot64(asSVMRegisters* regs, const asDWORD* bc);
int BcAddi64(asSVMRegisters* regs, const asDWORD* bc);
int BcSubi64(asSVMRegisters* regs, const asDWORD* bc);
int BcMuli64(asSVMRegisters* regs, const asDWORD* bc);
int BcDivi64(asSVMRegisters* regs, const asDWORD* bc);
int BcModi64(asSVMRegisters* regs, const asDWORD* bc);
int BcDivu64(asSVMRegisters* regs, const asDWORD* bc);
int BcModu64(asSVMRegisters* regs, const asDWORD* bc);
int BcBand64(asSVMRegisters* regs, const asDWORD* bc);
int BcBor64(asSVMRegisters* regs, const asDWORD* bc);
int BcBxor64(asSVMRegisters* regs, const asDWORD* bc);
int BcBsll64(asSVMRegisters* regs, const asDWORD* bc);
int BcBsrl64(asSVMRegisters* regs, const asDWORD* bc);
int BcBsra64(asSVMRegisters* regs, const asDWORD* bc);

// Float / Double helpers
int BcNegf(asSVMRegisters* regs, const asDWORD* bc);
int BcNegd(asSVMRegisters* regs, const asDWORD* bc);
int BcIncf(asSVMRegisters* regs, const asDWORD* bc);
int BcDecf(asSVMRegisters* regs, const asDWORD* bc);
int BcIncd(asSVMRegisters* regs, const asDWORD* bc);
int BcDecd(asSVMRegisters* regs, const asDWORD* bc);
int BcItof(asSVMRegisters* regs, const asDWORD* bc);
int BcFtoi(asSVMRegisters* regs, const asDWORD* bc);
int BcUtof(asSVMRegisters* regs, const asDWORD* bc);
int BcFtoU(asSVMRegisters* regs, const asDWORD* bc);
int BcDtoi(asSVMRegisters* regs, const asDWORD* bc);
int BcDtoU(asSVMRegisters* regs, const asDWORD* bc);
int BcDtof(asSVMRegisters* regs, const asDWORD* bc);
int BcItod(asSVMRegisters* regs, const asDWORD* bc);
int BcUtod(asSVMRegisters* regs, const asDWORD* bc);
int BcFtod(asSVMRegisters* regs, const asDWORD* bc);
int BcFtoi64(asSVMRegisters* regs, const asDWORD* bc);
int BcDtoi64(asSVMRegisters* regs, const asDWORD* bc);
int BcFtoU64(asSVMRegisters* regs, const asDWORD* bc);
int BcDtoU64(asSVMRegisters* regs, const asDWORD* bc);
int BcI64tof(asSVMRegisters* regs, const asDWORD* bc);
int BcU64tof(asSVMRegisters* regs, const asDWORD* bc);
int BcI64tod(asSVMRegisters* regs, const asDWORD* bc);
int BcU64tod(asSVMRegisters* regs, const asDWORD* bc);
int BcAddf(asSVMRegisters* regs, const asDWORD* bc);
int BcSubf(asSVMRegisters* regs, const asDWORD* bc);
int BcMulf(asSVMRegisters* regs, const asDWORD* bc);
int BcDivf(asSVMRegisters* regs, const asDWORD* bc);
int BcModf(asSVMRegisters* regs, const asDWORD* bc);
int BcAddd(asSVMRegisters* regs, const asDWORD* bc);
int BcSubd(asSVMRegisters* regs, const asDWORD* bc);
int BcMuld(asSVMRegisters* regs, const asDWORD* bc);
int BcDivd(asSVMRegisters* regs, const asDWORD* bc);
int BcModd(asSVMRegisters* regs, const asDWORD* bc);
int BcAddIf(asSVMRegisters* regs, const asDWORD* bc);
int BcSubIf(asSVMRegisters* regs, const asDWORD* bc);
int BcMulIf(asSVMRegisters* regs, const asDWORD* bc);

// Power helpers
int BcPowi(asSVMRegisters* regs, const asDWORD* bc);
int BcPowu(asSVMRegisters* regs, const asDWORD* bc);
int BcPowf(asSVMRegisters* regs, const asDWORD* bc);
int BcPowd(asSVMRegisters* regs, const asDWORD* bc);
int BcPowdi(asSVMRegisters* regs, const asDWORD* bc);
int BcPowi64(asSVMRegisters* regs, const asDWORD* bc);
int BcPowu64(asSVMRegisters* regs, const asDWORD* bc);

// Object / Reference / List helpers
int BcAlloc(asSVMRegisters* regs, const asDWORD* bc);
int BcFree(asSVMRegisters* regs, const asDWORD* bc);
int BcLoadObj(asSVMRegisters* regs, const asDWORD* bc);
int BcStoreObj(asSVMRegisters* regs, const asDWORD* bc);
int BcGetObj(asSVMRegisters* regs, const asDWORD* bc);
int BcGetObjRef(asSVMRegisters* regs, const asDWORD* bc);
int BcGetRef(asSVMRegisters* regs, const asDWORD* bc);
int BcRefCpy(asSVMRegisters* regs, const asDWORD* bc);
int BcRefCpyV(asSVMRegisters* regs, const asDWORD* bc);
int BcChkRef(asSVMRegisters* regs, const asDWORD* bc);
int BcChkRefS(asSVMRegisters* regs, const asDWORD* bc);
int BcChkNullV(asSVMRegisters* regs, const asDWORD* bc);
int BcChkNullS(asSVMRegisters* regs, const asDWORD* bc);
int BcCast(asSVMRegisters* regs, const asDWORD* bc);
int BcAllocMem(asSVMRegisters* regs, const asDWORD* bc);
int BcSetListSize(asSVMRegisters* regs, const asDWORD* bc);
int BcPshListElmnt(asSVMRegisters* regs, const asDWORD* bc);
int BcSetListType(asSVMRegisters* regs, const asDWORD* bc);

// Runtime / Call / Control helpers
int BcJitEntry(asSVMRegisters* regs, const asDWORD* bc);
int BcCall(asSVMRegisters* regs, const asDWORD* bc);
int BcRet(asSVMRegisters* regs, const asDWORD* bc);
int BcCallSys(asSVMRegisters* regs, const asDWORD* bc);
int BcCallBnd(asSVMRegisters* regs, const asDWORD* bc);
int BcCallIntf(asSVMRegisters* regs, const asDWORD* bc);
int BcCallPtr(asSVMRegisters* regs, const asDWORD* bc);
int BcThiscall1(asSVMRegisters* regs, const asDWORD* bc);
int BcJmpP(asSVMRegisters* regs, const asDWORD* bc);
int BcSuspend(asSVMRegisters* regs, const asDWORD* bc);

} // namespace asjit::bc::helpers
