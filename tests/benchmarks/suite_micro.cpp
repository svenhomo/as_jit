#include "bench_runner.h"

namespace asjit::bench {

bool RunMicroSuite(const BenchOptions& opts) {
    std::vector<BenchCase> cases = {
        {
            "int32_loop_1e7",
            "int main() { int sum = 0; int i = 0; int limit = 10000000; int one = 1; "
            "while (i < limit) { sum = sum + i; i = i + one; } return sum; }",
            {},
        },
        {
            "int64_loop_1e7",
            "int main() { int64 sum = 0; int64 i = 0; int64 limit = 10000000; "
            "while (i < limit) { sum = sum + i; i = i + 1; } return int(sum); }",
            {},
        },
        {
            "local_copy32_1e7",
            "int main() { int src = 1; int dst = 0; int i = 0; int limit = 10000000; "
            "while (i < limit) { dst = src; src = dst + 1; i++; } return dst; }",
            {},
        },
        {
            "local_copy64_1e7",
            "int main() { int64 src = 1; int64 dst = 0; int i = 0; int limit = 10000000; "
            "while (i < limit) { dst = src; src = dst + 1; i++; } return int(dst); }",
            {},
        },
        {
            "float_poly_2e6",
            "int main() { float x = 1.0001f; float acc = 0.0f; "
            "for (int i = 0; i < 2000000; i++) { acc = acc * 0.9999f + x * 1.25f - 0.5f; } "
            "return int(acc * 100.0f); }",
            {},
        },
        {
            "double_poly_2e6",
            "int main() { double x = 1.0001; double acc = 0.0; "
            "for (int i = 0; i < 2000000; i++) { acc = acc * 0.9999 + x * 1.25 - 0.5; } "
            "return int(acc * 100.0); }",
            {},
        },
        {
            "simd_float8_1e6",
            "int main() { "
            "float a0=1.0f,a1=2.0f,a2=3.0f,a3=4.0f,a4=5.0f,a5=6.0f,a6=7.0f,a7=8.0f; "
            "float b0=0.1f,b1=0.2f,b2=0.3f,b3=0.4f,b4=0.5f,b5=0.6f,b6=0.7f,b7=0.8f; "
            "for (int i = 0; i < 1000000; i++) { "
            "a0+=b0;a1+=b1;a2+=b2;a3+=b3;a4+=b4;a5+=b5;a6+=b6;a7+=b7; "
            "a0*=0.999f;a1*=0.999f;a2*=0.999f;a3*=0.999f;a4*=0.999f;a5*=0.999f;a6*=0.999f;a7*=0.999f; "
            "} return int(a0+a1+a2+a3+a4+a5+a6+a7); }",
            {},
        },
        {
            "simd_double4_1e6",
            "int main() { "
            "double a0=1.0,a1=2.0,a2=3.0,a3=4.0; "
            "double b0=0.1,b1=0.2,b2=0.3,b3=0.4; "
            "for (int i = 0; i < 1000000; i++) { "
            "a0+=b0;a1+=b1;a2+=b2;a3+=b3; "
            "a0*=b0;a1*=b1;a2*=b2;a3*=b3; "
            "a0-=b0;a1-=b1;a2-=b2;a3-=b3; "
            "} return int((a0+a1+a2+a3)*1000.0); }",
            {},
        },
        {
            "switch_table_2e6",
            "int main() { int s = 0; for (int i = 0; i < 2000000; i++) { "
            "switch (i & 7) { "
            "case 0: s += 1; break; case 1: s += 3; break; case 2: s += 5; break; "
            "case 3: s += 7; break; case 4: s += 2; break; case 5: s += 4; break; "
            "case 6: s += 6; break; default: s += 8; break; } } return s; }",
            {},
        },
        {
            "syscall_i32_1e6",
            "int main() { int v = 0; for (int i = 0; i < 1000000; i++) { v = addOne(v); } return v; }",
            {},
        },
        {
            "syscall_i64_1e6",
            "int main() { int64 v = 0; for (int i = 0; i < 1000000; i++) { v = addOne64(v); } return int(v); }",
            {},
        },
        {
            "funcptr_call_1e6",
            "funcdef int Unary(int); int main() { Unary@ fn = @addOne; int v = 0; "
            "for (int i = 0; i < 1000000; i++) { v = fn(v); } return v; }",
            {},
        },
        {
            "imported_call_1e6",
            "import int hostAdd(int) from 'host'; int main() { int v = 0; "
            "for (int i = 0; i < 1000000; i++) { v = hostAdd(v); } return v; }",
            [](asIScriptEngine* engine, asIScriptModule* mod) {
                asIScriptFunction* fn = engine->GetGlobalFunctionByDecl("int addOne(int)");
                return fn && mod->BindImportedFunction(0, fn) >= 0;
            },
        },
    };

    return RunStandardBenchSuite("Microbenchmark Suite", cases, opts);
}

} // namespace asjit::bench
