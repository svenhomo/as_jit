#include "analysis/peephole_analyzer.h"
#include "bytecode/bc_traits.h"

#include <as_objecttype.h>

namespace asjit::analysis {

namespace {

bool IsValueRegisterDeadFrom(const bc::DecodedFunction& decoded, size_t start) {
    const size_t n = decoded.instructions.size();
    std::vector<uint8_t> visited(n, 0);
    size_t cur = start;
    while (cur < n) {
        if (visited[cur]) return false;
        visited[cur] = 1;
        const asEBCInstr op = decoded.instructions[cur].op;
        if (bc::ReadsValueRegister(op)) return false;
        if (bc::WritesValueRegister(op)) return true;
        if (op == asBC_JMP) {
            const int32_t target = decoded.BranchTargetIndex(cur);
            if (target < 0) return false;
            cur = static_cast<size_t>(target);
            continue;
        }
        if (!bc::TransparentForVrDead(op)) return false;
        ++cur;
    }
    return false;
}

bool StartsVrForward(asEBCInstr op) noexcept {
    switch (op) {
    case asBC_CpyVtoR4:
    case asBC_LDV:
    case asBC_LoadVObjR:
    case asBC_LoadThisR:
    case asBC_LoadRObjR:
    case asBC_PopRPtr:
    case asBC_Thiscall1:
    case asBC_CALLSYS:
        return true;
    default:
        return false;
    }
}

void AnalyzeRefCopyFusions(const bc::DecodedFunction& decoded, const CfgInfo& cfg, PeepholePlan& out) {
    const size_t n = decoded.instructions.size();
    for (size_t i = 0; i + 2 < n; ++i) {
        if (decoded.instructions[i].op != asBC_PshVPtr ||
            decoded.instructions[i + 1].op != asBC_RefCpyV ||
            cfg.needsLabel[i + 1]) {
            continue;
        }
        const asDWORD* copyIp = decoded.IpOf(i + 1);
        auto* copyType = reinterpret_cast<asCObjectType*>(asBC_PTRARG(copyIp));
        if (!copyType || !(copyType->flags & (asOBJ_SCRIPT_OBJECT | asOBJ_FUNCDEF))) {
            continue;
        }

        uint8_t span = 0;
        if (decoded.instructions[i + 2].op == asBC_PopPtr && !cfg.needsLabel[i + 2]) {
            span = 3;
        } else if (i + 3 < n &&
                   !cfg.needsLabel[i + 2] && !cfg.needsLabel[i + 3] &&
                   ((decoded.instructions[i + 2].op == asBC_FREE && decoded.instructions[i + 3].op == asBC_PopPtr) ||
                    (decoded.instructions[i + 2].op == asBC_PopPtr && decoded.instructions[i + 3].op == asBC_FREE))) {
            const asDWORD* pushIp = decoded.IpOf(i);
            const size_t freeIdx = (decoded.instructions[i + 2].op == asBC_FREE) ? (i + 2) : (i + 3);
            const asDWORD* freeIp = decoded.IpOf(freeIdx);
            if (asBC_SWORDARG0(pushIp) == asBC_SWORDARG0(freeIp) &&
                asBC_SWORDARG0(pushIp) != asBC_SWORDARG0(copyIp) &&
                asBC_PTRARG(copyIp) == asBC_PTRARG(freeIp)) {
                span = 4;
            }
        }
        if (span == 0) continue;
        out.refCopySpan[i] = span;
        for (uint8_t k = 1; k < span; ++k) {
            out.refCopySkip[i + k] = 1;
        }
        i += span - 1;
    }
}

bool AnalyzeCmpBranchFusions(const bc::DecodedFunction& decoded, const CfgInfo& cfg, PeepholePlan& out) {
    const size_t n = decoded.instructions.size();
    for (size_t i = 0; i + 1 < n; ++i) {
        const asEBCInstr op = decoded.instructions[i].op;
        const bool isFusableCmp =
            op == asBC_CMPi || op == asBC_CMPIi ||
            op == asBC_CMPu || op == asBC_CMPIu ||
            op == asBC_CmpPtr ||
            op == asBC_CMPi64 || op == asBC_CMPu64 ||
            op == asBC_CMPf || op == asBC_CMPd || op == asBC_CMPIf;
        if (!isFusableCmp) continue;

        size_t branchIdx = i + 1;
        bool invert = false;
        if (i + 2 < n &&
            (decoded.instructions[i + 1].op == asBC_TZ || decoded.instructions[i + 1].op == asBC_TNZ) &&
            !cfg.needsLabel[i + 1] && !cfg.needsLabel[i + 2]) {
            const asEBCInstr b2 = decoded.instructions[i + 2].op;
            if (b2 == asBC_JZ || b2 == asBC_JNZ || b2 == asBC_JLowZ || b2 == asBC_JLowNZ) {
                invert = (decoded.instructions[i + 1].op == asBC_TZ);
                branchIdx = i + 2;
            } else {
                continue;
            }
        } else if (!bc::IsConditionalBranch(decoded.instructions[i + 1].op) || cfg.needsLabel[i + 1]) {
            continue;
        }

        const int32_t targetIdx = decoded.BranchTargetIndex(branchIdx);
        if (targetIdx < 0) return false;

        const bool fallDead = IsValueRegisterDeadFrom(decoded, branchIdx + 1);
        const bool takenDead = IsValueRegisterDeadFrom(decoded, static_cast<size_t>(targetIdx));

        asEBCInstr effBranch = decoded.instructions[branchIdx].op;
        if (invert) {
            switch (effBranch) {
            case asBC_JZ:     effBranch = asBC_JNZ; break;
            case asBC_JNZ:    effBranch = asBC_JZ; break;
            case asBC_JLowZ:  effBranch = asBC_JLowNZ; break;
            case asBC_JLowNZ: effBranch = asBC_JLowZ; break;
            default: break;
            }
        }

        int8_t fallVal = 2;
        switch (effBranch) {
        case asBC_JNZ:
        case asBC_JLowNZ: fallVal = 0; break;
        case asBC_JNS:    fallVal = -1; break;
        case asBC_JNP:    fallVal = 1; break;
        default: break;
        }

        if (takenDead && (fallDead || fallVal != 2)) {
            const auto delta = static_cast<uint8_t>(branchIdx - i);
            out.cmpFusions[i] = CmpBranchFusion{
                .branchDelta = delta,
                .invert      = invert,
                .fallValue   = fallDead ? int8_t{2} : fallVal,
            };
            for (uint8_t k = 1; k <= delta; ++k) {
                out.skipByCmpFusion[i + k] = 1;
            }
        }
    }
    return true;
}

void AnalyzeVrForwards(const bc::DecodedFunction& decoded, const CfgInfo& cfg, PeepholePlan& out) {
    const size_t n = decoded.instructions.size();
    for (size_t i = 0; i + 1 < n; ++i) {
        if (!StartsVrForward(decoded.instructions[i].op)) continue;
        size_t j = i + 1;
        while (j < n) {
            if (cfg.needsLabel[j] || out.refCopySkip[j] || out.skipByCmpFusion[j]) break;
            const asEBCInstr op = decoded.instructions[j].op;
            if (bc::ReadsValueRegisterPointerOrLow(op)) {
                // asBC_CALLSYS only forwards 32-bit scalar returns to CpyRtoV4
                if (decoded.instructions[i].op == asBC_CALLSYS && op != asBC_CpyRtoV4) break;
                out.vrForwardSpan[i] = static_cast<uint8_t>(j - i);
                out.vrForwardConsume[j] = 1;
                out.vrForwardDead[j] = IsValueRegisterDeadFrom(decoded, j + 1) ? 1 : 0;
                break;
            }
            if (bc::WritesValueRegister(op) || bc::ReadsValueRegister(op)) break;
            if (bc::IsCallBoundary(op) || !bc::PreservesValueRegister(op)) break;
            ++j;
        }
    }
}

void AnalyzeSimdWindows(const bc::DecodedFunction& decoded,
                        const CfgInfo& cfg,
                        const ArchBudget& budget,
                        PeepholePlan& out) {
    if (!budget.enableSimd) return;
    const size_t n = decoded.instructions.size();

    auto tryMatch = [&](size_t start, uint8_t lanes, uint8_t stride, bool isDouble, bool isImm) -> bool {
        const size_t span = static_cast<size_t>(lanes - 1) * stride + 1;
        if (start + span > n) return false;
        const asEBCInstr op = decoded.instructions[start].op;
        const int32_t elemDwords = isDouble ? 2 : 1;

        int32_t firstDst = 0;
        int32_t firstRight = 0;
        int32_t step = 0;
        asDWORD firstImm = 0;

        for (uint8_t lane = 0; lane < lanes; ++lane) {
            const size_t cur = start + static_cast<size_t>(lane) * stride;
            if (lane > 0 && stride == 2) {
                const size_t prev = cur - 1;
                if (decoded.instructions[prev].op != asBC_JitEntry || !cfg.needsLabel[prev]) {
                    return false;
                }
            }
            if (decoded.instructions[cur].op != op ||
                (lane > 0 && cfg.needsLabel[cur]) ||
                out.refCopySkip[cur] || out.skipByCmpFusion[cur] ||
                out.cmpFusions[cur].branchDelta != 0) {
                return false;
            }

            const asDWORD* ip = decoded.IpOf(cur);
            const int32_t dst = asBC_SWORDARG0(ip);
            const int32_t lhs = asBC_SWORDARG1(ip);
            if (dst != lhs) return false;

            if (isImm) {
                const asDWORD imm = asBC_DWORDARG(ip + 1);
                if (lane == 0) {
                    firstDst = dst;
                    firstImm = imm;
                } else {
                    if (imm != firstImm) return false;
                    const int32_t diff = dst - firstDst;
                    if (lane == 1) {
                        if (diff != elemDwords && diff != -elemDwords) return false;
                        step = diff;
                    } else if (diff != step * static_cast<int32_t>(lane)) {
                        return false;
                    }
                }
            } else {
                const int32_t rhs = asBC_SWORDARG2(ip);
                if (lane == 0) {
                    firstDst = dst;
                    firstRight = rhs;
                } else {
                    const int32_t diffDst = dst - firstDst;
                    const int32_t diffRhs = rhs - firstRight;
                    if (lane == 1) {
                        if ((diffDst != elemDwords && diffDst != -elemDwords) || diffRhs != diffDst) {
                            return false;
                        }
                        step = diffDst;
                    } else if (diffDst != step * static_cast<int32_t>(lane) ||
                               diffRhs != step * static_cast<int32_t>(lane)) {
                        return false;
                    }
                }
            }
        }

        if (!isImm) {
            const int32_t lastDst = firstDst + step * static_cast<int32_t>(lanes - 1);
            const int32_t lastRight = firstRight + step * static_cast<int32_t>(lanes - 1);
            const int32_t minDst = firstDst < lastDst ? firstDst : lastDst;
            const int32_t maxDst = firstDst > lastDst ? firstDst : lastDst;
            const int32_t minRight = firstRight < lastRight ? firstRight : lastRight;
            const int32_t maxRight = firstRight > lastRight ? firstRight : lastRight;
            const bool overlaps = !(maxDst < minRight || maxRight < minDst);
            if (overlaps && firstDst != firstRight) return false;
        }

        out.simdWindows[start] = SimdWindow{
            .span        = static_cast<uint8_t>(span),
            .lanes       = lanes,
            .stride      = stride,
            .isImmediate = isImm,
            .isDouble    = isDouble,
            .descending  = (step < 0),
            .op          = op,
        };
        out.hasSimdWindows = true;
        return true;
    };

    for (size_t i = 0; i < n; ++i) {
        const asEBCInstr op = decoded.instructions[i].op;
        if (op == asBC_ADDf || op == asBC_SUBf || op == asBC_MULf) {
            bool matched = false;
            if (budget.maxSimdFloatW >= 8) {
                matched = tryMatch(i, 8, 2, false, false) || tryMatch(i, 8, 1, false, false);
            }
            if (!matched && budget.maxSimdFloatW >= 4) {
                matched = tryMatch(i, 4, 2, false, false) || tryMatch(i, 4, 1, false, false);
            }
            if (matched) i += out.simdWindows[i].span - 1;
        } else if (op == asBC_ADDIf || op == asBC_SUBIf || op == asBC_MULIf) {
            bool matched = false;
            if (budget.maxSimdFloatW >= 8) {
                matched = tryMatch(i, 8, 2, false, true) || tryMatch(i, 8, 1, false, true);
            }
            if (!matched && budget.maxSimdFloatW >= 4) {
                matched = tryMatch(i, 4, 2, false, true) || tryMatch(i, 4, 1, false, true);
            }
            if (matched) i += out.simdWindows[i].span - 1;
        } else if (op == asBC_ADDd || op == asBC_SUBd || op == asBC_MULd) {
            bool matched = false;
            if (budget.maxSimdDoubleW >= 4) {
                matched = tryMatch(i, 4, 2, true, false) || tryMatch(i, 4, 1, true, false);
            }
            if (!matched && budget.maxSimdDoubleW >= 2) {
                matched = tryMatch(i, 2, 2, true, false) || tryMatch(i, 2, 1, true, false);
            }
            if (matched) i += out.simdWindows[i].span - 1;
        }
    }
}

} // namespace

bool AnalyzePeepholes(const bc::DecodedFunction& decoded,
                      const CfgInfo& cfg,
                      const ArchBudget& budget,
                      bool inlineFieldMemory,
                      PeepholePlan& out) {
    const size_t n = decoded.instructions.size();
    out.cmpFusions.assign(n, CmpBranchFusion{});
    out.skipByCmpFusion.assign(n, 0);
    out.vrForwardSpan.assign(n, 0);
    out.vrForwardConsume.assign(n, 0);
    out.vrForwardDead.assign(n, 0);
    out.refCopySpan.assign(n, 0);
    out.refCopySkip.assign(n, 0);
    out.simdWindows.assign(n, SimdWindow{});
    out.hasSimdWindows = false;

    AnalyzeRefCopyFusions(decoded, cfg, out);
    if (!AnalyzeCmpBranchFusions(decoded, cfg, out)) {
        return false;
    }
    if (inlineFieldMemory) {
        AnalyzeVrForwards(decoded, cfg, out);
    }
    AnalyzeSimdWindows(decoded, cfg, budget, out);
    return true;
}

} // namespace asjit::analysis
