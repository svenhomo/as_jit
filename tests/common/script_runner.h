#pragma once

#include <angelscript.h>

#include <array>
#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace asjit::test {

struct RunResult {
    int         state = -1;
    int32_t     ret   = 0;
    std::string out;
    std::string exc;

    [[nodiscard]] bool operator==(const RunResult&) const noexcept = default;
};

[[nodiscard]] std::optional<std::string> LoadScriptFile(const std::filesystem::path& path);

asIScriptModule* BuildModule(asIScriptEngine* engine,
                             std::string_view name,
                             std::string_view code);

RunResult RunMain(asIScriptModule* mod);

RunResult RunMainWithStepSuspend(asIScriptModule* mod, int suspendInterval, int& suspendCount);

RunResult RunMainWithAbort(asIScriptModule* mod, int abortAfterLines, int& linesExecuted);

RunResult RunMainWithExceptionCallback(asIScriptModule* mod, int& excCallbackCount, std::string& excCallbackMsg);

RunResult RunCoroutinesInterleaved(asIScriptModule* mod,
                                   const char* fnA,
                                   const char* fnB,
                                   int suspendInterval,
                                   int& totalSuspends);

[[nodiscard]] bool SaveModuleByteCode(asIScriptModule* mod, std::vector<uint8_t>& outBytes);
asIScriptModule* LoadModuleByteCode(asIScriptEngine* engine,
                                    std::string_view name,
                                    const std::vector<uint8_t>& bytes);

RunResult BuildAndRun(asIScriptEngine* engine,
                      std::string_view name,
                      std::string_view code);

RunResult BuildPairAndRun(asIScriptEngine* engine,
                          std::string_view providerName,
                          std::string_view providerCode,
                          std::string_view consumerName,
                          std::string_view consumerCode,
                          bool bindImports);

RunResult BuildImportedSystemAndRun(asIScriptEngine* engine,
                                    std::string_view name,
                                    std::string_view code,
                                    const char* hostDecl,
                                    const char* importDecl);

void CollectEngineOpcodes(asIScriptEngine* engine, std::array<int, asBC_MAXBYTECODE>& counts);

[[nodiscard]] bool ModuleHasJitFunctions(asIScriptModule* mod);
[[nodiscard]] bool ModuleHasOpcode(asIScriptModule* mod, asEBCInstr expected);
[[nodiscard]] bool FunctionHasOpcode(asIScriptFunction* fn, asEBCInstr expected);

} // namespace asjit::test
