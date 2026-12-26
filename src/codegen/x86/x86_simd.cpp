#include "codegen/x86/x86_emit_context.h"

#include <algorithm>
#include <array>

namespace asjit::codegen::x86be {

size_t EmitSimdWindow(X86EmitContext& ctx, size_t index) {
    using namespace asmjit;
    const auto& win = ctx.fa.peephole.simdWindows[index];
    if (win.span == 0 || !ctx.UseSimd()) return 0;

    auto& cc = ctx.cc;
    const asDWORD* firstIp = ctx.fa.decoded.IpOf(index);
    const int32_t firstDst = asBC_SWORDARG0(firstIp);
    const int32_t elemDwords = win.isDouble ? 2 : 1;

    // Lowest address corresponds to the highest dword offset in frame (fp - highestOff * 4)
    int32_t highestDst = firstDst;
    if (!win.descending) {
        highestDst = firstDst + static_cast<int32_t>(win.lanes - 1) * elemDwords;
    }

    const bool wideYmm = (win.isDouble && win.lanes == 4) || (!win.isDouble && win.lanes == 8);
    if (wideYmm && !ctx.UseAvx()) return 0;

    const x86::Mem dstMem = wideYmm
        ? x86::ymmword_ptr(ctx.fp, -highestDst * 4)
        : x86::xmmword_ptr(ctx.fp, -highestDst * 4);

    if (win.isImmediate) {
        std::array<uint32_t, 8> consts{};
        const uint32_t imm = asBC_DWORDARG(firstIp + 1);
        for (uint8_t k = 0; k < win.lanes; ++k) consts[k] = imm;
        const x86::Mem cMem = cc.new_const(ConstPoolScope::kLocal, consts.data(),
                                           static_cast<size_t>(win.lanes) * sizeof(uint32_t));
        x86::Vec v = wideYmm ? cc.new_ymm_ps("simdF") : cc.new_xmm_ps("simdF");
        if (wideYmm) {
            cc.vmovups(v, dstMem);
            if (win.op == asBC_ADDIf)      cc.vaddps(v, v, cMem);
            else if (win.op == asBC_SUBIf) cc.vsubps(v, v, cMem);
            else                           cc.vmulps(v, v, cMem);
            cc.vmovups(dstMem, v);
        } else if (ctx.UseAvx()) {
            cc.vmovups(v, dstMem);
            if (win.op == asBC_ADDIf)      cc.vaddps(v, v, cMem);
            else if (win.op == asBC_SUBIf) cc.vsubps(v, v, cMem);
            else                           cc.vmulps(v, v, cMem);
            cc.vmovups(dstMem, v);
        } else {
            cc.movups(v, dstMem);
            if (win.op == asBC_ADDIf)      cc.addps(v, cMem);
            else if (win.op == asBC_SUBIf) cc.subps(v, cMem);
            else                           cc.mulps(v, cMem);
            cc.movups(dstMem, v);
        }
    } else {
        const int32_t firstRight = asBC_SWORDARG2(firstIp);
        const int32_t highestRight = win.descending
            ? firstRight
            : firstRight + static_cast<int32_t>(win.lanes - 1) * elemDwords;
        const x86::Mem rhsMem = wideYmm
            ? x86::ymmword_ptr(ctx.fp, -highestRight * 4)
            : x86::xmmword_ptr(ctx.fp, -highestRight * 4);

        if (win.isDouble) {
            x86::Vec a = wideYmm ? cc.new_ymm_pd("simdDa") : cc.new_xmm_pd("simdDa");
            x86::Vec b = wideYmm ? cc.new_ymm_pd("simdDb") : cc.new_xmm_pd("simdDb");
            if (wideYmm || ctx.UseAvx()) {
                cc.vmovupd(a, dstMem);
                cc.vmovupd(b, rhsMem);
                if (win.op == asBC_ADDd)      cc.vaddpd(a, a, b);
                else if (win.op == asBC_SUBd) cc.vsubpd(a, a, b);
                else                          cc.vmulpd(a, a, b);
                cc.vmovupd(dstMem, a);
            } else {
                cc.movupd(a, dstMem);
                cc.movupd(b, rhsMem);
                if (win.op == asBC_ADDd)      cc.addpd(a, b);
                else if (win.op == asBC_SUBd) cc.subpd(a, b);
                else                          cc.mulpd(a, b);
                cc.movupd(dstMem, a);
            }
        } else {
            x86::Vec a = wideYmm ? cc.new_ymm_ps("simdFa") : cc.new_xmm_ps("simdFa");
            x86::Vec b = wideYmm ? cc.new_ymm_ps("simdFb") : cc.new_xmm_ps("simdFb");
            if (wideYmm || ctx.UseAvx()) {
                cc.vmovups(a, dstMem);
                cc.vmovups(b, rhsMem);
                if (win.op == asBC_ADDf)      cc.vaddps(a, a, b);
                else if (win.op == asBC_SUBf) cc.vsubps(a, a, b);
                else                          cc.vmulps(a, a, b);
                cc.vmovups(dstMem, a);
            } else {
                cc.movups(a, dstMem);
                cc.movups(b, rhsMem);
                if (win.op == asBC_ADDf)      cc.addps(a, b);
                else if (win.op == asBC_SUBf) cc.subps(a, b);
                else                          cc.mulps(a, b);
                cc.movups(dstMem, a);
            }
        }
    }

    // If interleaved with asBC_JitEntry, emit scalar resume stubs for mid-window OSR/resume labels
    if (win.stride == 2) {
        Label done = cc.new_label();
        cc.jmp(done);
        for (uint8_t lane = 1; lane < win.lanes; ++lane) {
            const size_t cur = index + static_cast<size_t>(lane) * win.stride;
            cc.bind(ctx.labels[cur - 1]);
            EmitNumeric(ctx, cur, ctx.fa.decoded.instructions[cur], ctx.fa.decoded.IpOf(cur));
        }
        cc.bind(done);
    }

    return win.span;
}

} // namespace asjit::codegen::x86be
