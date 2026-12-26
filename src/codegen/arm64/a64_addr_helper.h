#pragma once

#include <asmjit/a64.h>

#include <cstdint>

namespace asjit::codegen::a64be {

// Safe AArch64 immediate arithmetic helpers (handle arbitrary signed/unsigned immediates beyond 12 bits)
void AddImm64(asmjit::a64::Compiler& cc, const asmjit::a64::Gp& dst, const asmjit::a64::Gp& src, int64_t imm);
void SubImm64(asmjit::a64::Compiler& cc, const asmjit::a64::Gp& dst, const asmjit::a64::Gp& src, int64_t imm);
void AddImm32(asmjit::a64::Compiler& cc, const asmjit::a64::Gp& dst, const asmjit::a64::Gp& src, int32_t imm);
void SubImm32(asmjit::a64::Compiler& cc, const asmjit::a64::Gp& dst, const asmjit::a64::Gp& src, int32_t imm);

void CmpImm32(asmjit::a64::Compiler& cc, const asmjit::a64::Gp& regW, int32_t imm);
void CmpImmU32(asmjit::a64::Compiler& cc, const asmjit::a64::Gp& regW, uint32_t imm);
void CmpImm64(asmjit::a64::Compiler& cc, const asmjit::a64::Gp& regX, int64_t imm);

inline void MovImmPtr(asmjit::a64::Compiler& cc, const asmjit::a64::Gp& dstX, const void* ptr) {
    cc.mov(dstX, asmjit::Imm(reinterpret_cast<intptr_t>(ptr)));
}

inline void LeaFrame(asmjit::a64::Compiler& cc,
                     const asmjit::a64::Gp& dstX,
                     const asmjit::a64::Gp& fp,
                     int32_t dwordOff) {
    AddImm64(cc, dstX, fp, -static_cast<int64_t>(dwordOff) * 4);
}

// Safe base+disp loads and stores handling unscaled/negative/large offsets cleanly
void Load8Z(asmjit::a64::Compiler& cc, const asmjit::a64::Gp& base, int64_t disp, const asmjit::a64::Gp& dstW);
void Store8(asmjit::a64::Compiler& cc, const asmjit::a64::Gp& base, int64_t disp, const asmjit::a64::Gp& srcW);
void Load16Z(asmjit::a64::Compiler& cc, const asmjit::a64::Gp& base, int64_t disp, const asmjit::a64::Gp& dstW);
void Store16(asmjit::a64::Compiler& cc, const asmjit::a64::Gp& base, int64_t disp, const asmjit::a64::Gp& srcW);

void Load32(asmjit::a64::Compiler& cc, const asmjit::a64::Gp& base, int64_t disp, const asmjit::a64::Gp& dstW);
void Store32(asmjit::a64::Compiler& cc, const asmjit::a64::Gp& base, int64_t disp, const asmjit::a64::Gp& srcW);
void StoreZero32(asmjit::a64::Compiler& cc, const asmjit::a64::Gp& base, int64_t disp);

void Load64(asmjit::a64::Compiler& cc, const asmjit::a64::Gp& base, int64_t disp, const asmjit::a64::Gp& dstX);
void Store64(asmjit::a64::Compiler& cc, const asmjit::a64::Gp& base, int64_t disp, const asmjit::a64::Gp& srcX);
void StoreZero64(asmjit::a64::Compiler& cc, const asmjit::a64::Gp& base, int64_t disp);
void StoreImmPtr(asmjit::a64::Compiler& cc, const asmjit::a64::Gp& base, int64_t disp, const void* ptr);

void LoadFloat(asmjit::a64::Compiler& cc, const asmjit::a64::Gp& base, int64_t disp, const asmjit::a64::Vec& dstS);
void StoreFloat(asmjit::a64::Compiler& cc, const asmjit::a64::Gp& base, int64_t disp, const asmjit::a64::Vec& srcS);
void LoadDouble(asmjit::a64::Compiler& cc, const asmjit::a64::Gp& base, int64_t disp, const asmjit::a64::Vec& dstD);
void StoreDouble(asmjit::a64::Compiler& cc, const asmjit::a64::Gp& base, int64_t disp, const asmjit::a64::Vec& srcD);
void LoadVec128(asmjit::a64::Compiler& cc, const asmjit::a64::Gp& base, int64_t disp, const asmjit::a64::Vec& dstQ);
void StoreVec128(asmjit::a64::Compiler& cc, const asmjit::a64::Gp& base, int64_t disp, const asmjit::a64::Vec& srcQ);

} // namespace asjit::codegen::a64be
