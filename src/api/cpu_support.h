#pragma once

#include <asjit/config.hpp>
#include <asmjit/core.h>

namespace asjit::detail {

[[nodiscard]] CpuSupport EvaluateCpuSupport(const asmjit::CpuFeatures& features,
                                            bool requireAvx2) noexcept;

} // namespace asjit::detail
