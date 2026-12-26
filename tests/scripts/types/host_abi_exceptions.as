string g_out;

int main()
{
    // 1. All FastSysCall scalar specializations in a hot loop (Tier 1 -> Tier 2)
    int i32Sum = 0;
    int64 i64Sum = 0;
    float f32Sum = 0.0f;
    double f64Sum = 0.0;
    for (int i = 0; i < 100; i++)
    {
        i32Sum += host_i32_0() + host_i32_1(i & 7) + host_i32_2_throw(20 + i, 3);
        i32Sum += host_i32_3(1, 2, i & 3) + host_i32_4(1, 2, 3, i & 3);
        host_void_2(i, 5);
        i32Sum += host_get_void_sink();
        i64Sum += host_i64_1(int64(i)) + host_i64_2_throw(int64(i) + 100, 7);
        f32Sum += host_f32_1(float(i & 7));
        f64Sum += host_f64_1(double(i & 7));
    }
    g_out += itos(i32Sum) + "," + i64tos(i64Sum) + "," + ftos(f32Sum) + "," + dtos(f64Sum) + "\n";

    // 2. C++ std::runtime_error exceptions caught by script try/catch across EVERY FastSysCall & generic path
    int excCount = 0;
    try { host_i32_0_throw(); } catch { excCount += 1; }
    try { host_i32_1(-1); } catch { excCount += 2; }
    try { host_i32_2_throw(10, 0); } catch { excCount += 4; }
    try { host_i32_3(1, 2, -1); } catch { excCount += 8; }
    try { host_void_2(-1, 2); } catch { excCount += 16; }
    try { host_i64_1(-999); } catch { excCount += 32; }
    try { host_i64_2_throw(10, 0); } catch { excCount += 64; }
    try { host_f32_1(-200.0f); } catch { excCount += 128; }
    try { host_f64_1(-200.0); } catch { excCount += 256; }
    try { host_generic_sum(1, 2, -999); } catch { excCount += 512; }
    g_out += "fastSysExc=" + itos(excCount) + "\n";

    // 3. HostBuf: Thiscall1 (ICC_THISCALL, CDECL_OBJFIRST, CDECL_OBJLAST, virtual fallback) + THISCALL_OBJFIRST/LAST
    HostBuf@ buf = HostBuf();
    int bufAcc = 0;
    for (int i = 0; i < 80; i++)
    {
        int idx = i & 3;
        bufAcc += buf[idx] + buf.at_first(idx) + buf.at_last(idx) + buf.at_virt(idx);
    }
    buf[1] = 25;
    buf.at_first(2) = 35;
    buf.at_last(3) = 45;
    buf.at_virt(0) = 15;
    int auxSum = buf.aux_first(1) + buf.aux_last(2);
    g_out += itos(bufAcc) + "," + itos(buf[0] + buf[1] + buf[2] + buf[3]) + "," + itos(auxSum) + "\n";

    // Thiscall1 exception paths: null obj, C++ throw, AS SetException
    int tcExc = 0;
    HostBuf@ nullBuf = null;
    try { int v = nullBuf[0]; g_out += itos(v); } catch { tcExc += 1; }
    try { int v = buf[-1]; g_out += itos(v); } catch { tcExc += 2; }
    try { int v = buf[9]; g_out += itos(v); } catch { tcExc += 4; }
    try { int v = buf.at_first(9); g_out += itos(v); } catch { tcExc += 8; }
    try { int v = buf.at_last(-2); g_out += itos(v); } catch { tcExc += 16; }
    try { int v = buf.at_virt(9); g_out += itos(v); } catch { tcExc += 32; }
    try { array<int>@ nullArr = null; int v = nullArr[0]; g_out += itos(v); } catch { tcExc += 64; }
    try { array<int> a = {1, 2}; int v = a[5]; g_out += itos(v); } catch { tcExc += 128; }
    g_out += "thiscall1Exc=" + itos(tcExc) + "\n";

    // 4. GENERIC, STDCALL, THISCALL_ASGLOBAL, SCOPED, NOCOUNT, NOHANDLE
    int convSum = host_generic_sum(10, 20, 30) + host_stdcall_add(5, 7) + host_service_compute(4);
    int scopedVal = ScopedToken(21).read();
    NoCountBox@ ncb = get_nocount_box();
    ncb.set(88);
    int ncbVal = ncb.get();
    g_hostState.reset(10);
    int stateVal = g_hostState.add(5) + g_hostState.add(7);
    g_out += itos(convSum) + "," + itos(scopedVal) + "," + itos(ncbVal) + "," + itos(stateVal) + "\n";

    return excCount + tcExc + convSum + scopedVal + ncbVal + stateVal;
}
