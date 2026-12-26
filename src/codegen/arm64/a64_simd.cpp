#include "codegen/arm64/a64_emit_context.h"

namespace asjit::codegen::a64be {

size_t EmitSimdWindow(A64EmitContext& ctx, size_t index) {
    using namespace asmjit;
    const auto& win = ctx.fa.peephole.simdWindows[index];
    if (win.span == 0 || !ctx.UseSimd()) return 0;

    // AArch64 NEON is 128-bit: 4 floats or 2 doubles
    if ((win.isDouble && win.lanes != 2) || (!win.isDouble && win.lanes != 4)) {
        return 0;
    }

    auto& cc = ctx.cc;
    const asDWORD* firstIp = ctx.fa.decoded.IpOf(index);
    const int32_t firstDst = asBC_SWORDARG0(firstIp);
    const int32_t elemDwords = win.isDouble ? 2 : 1;

    int32_t highestDst = firstDst;
    if (!win.descending) {
        highestDst = firstDst + static_cast<int32_t>(win.lanes - 1) * elemDwords;
    }
    const int64_t dstDisp = -static_cast<int64_t>(highestDst) * 4;

    a64::Vec a = cc.new_vec_q("neonA");
    a64::Vec b = cc.new_vec_q("neonB");
    LoadVec128(cc, ctx.fp, dstDisp, a);

    if (win.isImmediate) {
        a64::Gp immW = cc.new_gp32("neonImm");
        cc.mov(immW, Imm(static_cast<uint32_t>(asBC_DWORDARG(firstIp + 1))));
        cc.dup(b.s4(), immW);
        if (win.op == asBC_ADDIf)      cc.fadd(a.s4(), a.s4(), b.s4());
        else if (win.op == asBC_SUBIf) cc.fsub(a.s4(), a.s4(), b.s4());
        else                           cc.fmul(a.s4(), a.s4(), b.s4());
    } else {
        const int32_t firstRight = asBC_SWORDARG2(firstIp);
        const int32_t highestRight = win.descending
            ? firstRight
            : firstRight + static_cast<int32_t>(win.lanes - 1) * elemDwords;
        const int64_t rhsDisp = -static_cast<int64_t>(highestRight) * 4;
        LoadVec128(cc, ctx.fp, rhsDisp, b);
        if (win.isDouble) {
            if (win.op == asBC_ADDd)      cc.fadd(a.d2(), a.d2(), b.d2());
            else if (win.op == asBC_SUBd) cc.fsub(a.d2(), a.d2(), b.d2());
            else                          cc.fmul(a.d2(), a.d2(), b.d2());
        } else {
            if (win.op == asBC_ADDf)      cc.fadd(a.s4(), a.s4(), b.s4());
            else if (win.op == asBC_SUBf) cc.fsub(a.s4(), a.s4(), b.s4());
            else                          cc.fmul(a.s4(), a.s4(), b.s4());
        }
    }

    StoreVec128(cc, ctx.fp, dstDisp, a);

    if (win.stride == 2) {
        Label done = cc.new_label();
        cc.b(done);
        for (uint8_t lane = 1; lane < win.lanes; ++lane) {
            const size_t cur = index + static_cast<size_t>(lane) * win.stride;
            cc.bind(ctx.labels[cur - 1]);
            EmitNumeric(ctx, cur, ctx.fa.decoded.instructions[cur], ctx.fa.decoded.IpOf(cur));
        }
        cc.bind(done);
    }

    return win.span;
}

} // namespace asjit::codegen::a64be
