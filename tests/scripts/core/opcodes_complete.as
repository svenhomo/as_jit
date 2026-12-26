string g_out;

int g_direct4 = 0;
int8 g_i8 = 5;
uint8 g_u8 = 200;
int16 g_i16 = -300;
uint16 g_u16 = 50000;
float g_f = 2.5f;
double g_d = 4.25;
int64 g_i64 = 10000000000;

class NarrowHolder
{
    int8 b = -10;
    uint8 ub = 12;
    int16 w = 1000;
    uint16 uw = 2000;
    float f = 1.5f;
    double d = 3.5;
    int64 big = 5000000000;
}

class CheckNode
{
    int val;
    CheckNode(int v) { val = v; }
}

bool invertFlag(bool f)
{
    return !f;
}

bool isLessBool(int a, int b)
{
    bool r = (a < b);
    return r;
}

int acceptNullable(CheckNode@ n)
{
    return n is null ? -1 : n.val;
}

CheckNode@ makeNullHandle(bool makeNull)
{
    if (makeNull) return null;
    return CheckNode(33);
}

int readByValueRef(const CheckNode &in n)
{
    return n.val + 1;
}

int readByInOutRef(CheckNode &inout n)
{
    n.val += 2;
    return n.val;
}

void writeGlobals(int x)
{
    g_direct4 = x;
    g_i8 = int8(x);
    g_i16 = int16(x * 10);
    g_i8--;
    g_i16++;
    g_f++;
    g_f--;
    g_d++;
    g_d--;
    g_i64++;
    g_i64--;
}

string test64ConversionsAndCmp(int si, uint ui, float fv, double dv, int64 s64a, int64 s64b, uint64 u64a, uint64 u64b)
{
    int64 fromI = int64(si);
    int64 fromU = int64(ui);
    int64 fromF = int64(fv);
    int64 fromD = int64(dv);
    float toF = float(s64a);
    double toD = double(s64a);
    double iToD = double(si);
    int64 not64 = ~s64a;

    string s = i64tos(fromI) + "," + i64tos(fromU) + "," + i64tos(fromF) + "," + i64tos(fromD) + "|";
    s += ftos(toF) + "," + dtos(toD) + "," + dtos(iToD) + "," + i64tos(not64) + "|";

    // CMPi64 (stored bool + fused branch)
    bool sc1 = (s64a < s64b);
    bool sc2 = (s64a <= s64b);
    bool sc3 = (s64a > s64b);
    bool sc4 = (s64a >= s64b);
    bool sc5 = (s64a == s64b);
    bool sc6 = (s64a != s64b);
    int sBranch = 0;
    if (s64a < s64b) sBranch += 1;
    if (s64a <= s64b) sBranch += 2;
    if (s64a > s64b) sBranch += 4;
    if (s64a >= s64b) sBranch += 8;
    if (s64a == s64b) sBranch += 16;
    if (s64a != s64b) sBranch += 32;

    // CMPu64 (stored bool + fused branch)
    bool uc1 = (u64a < u64b);
    bool uc2 = (u64a <= u64b);
    bool uc3 = (u64a > u64b);
    bool uc4 = (u64a >= u64b);
    bool uc5 = (u64a == u64b);
    bool uc6 = (u64a != u64b);
    int uBranch = 0;
    if (u64a < u64b) uBranch += 1;
    if (u64a <= u64b) uBranch += 2;
    if (u64a > u64b) uBranch += 4;
    if (u64a >= u64b) uBranch += 8;
    if (u64a == u64b) uBranch += 16;
    if (u64a != u64b) uBranch += 32;

    s += (sc1 ? "1" : "0") + (sc2 ? "1" : "0") + (sc3 ? "1" : "0") +
         (sc4 ? "1" : "0") + (sc5 ? "1" : "0") + (sc6 ? "1" : "0") + ":" + itos(sBranch) + "|";
    s += (uc1 ? "1" : "0") + (uc2 ? "1" : "0") + (uc3 ? "1" : "0") +
         (uc4 ? "1" : "0") + (uc5 ? "1" : "0") + (uc6 ? "1" : "0") + ":" + itos(uBranch);
    return s;
}

string testFloatAndPow(float fa, float fb, double da, double db, int ei, uint ua, uint ub, int64 s64, int64 se, uint64 u64, uint64 ue)
{
    float mf = fa % fb;       // MODf
    double md = da % db;      // MODd
    float subImm = fa - 1.25f; // SUBIf
    uint pu = ua ** ub;       // POWu
    float pf = fa ** fb;      // POWf
    double pd = da ** db;     // POWd
    double pdi = da ** ei;    // POWdi
    int64 pi64 = s64 ** se;   // POWi64
    uint64 pu64 = u64 ** ue;  // POWu64

    return ftos(mf) + "," + dtos(md) + "," + ftos(subImm) + "|" +
           utos(pu) + "," + ftos(pf) + "," + dtos(pd) + "," + dtos(pdi) + "|" +
           i64tos(pi64) + "," + u64tos(pu64);
}

void touchNarrowRefs(int8 bIn, int16 wIn, int8 &out rb, int16 &out rw)
{
    rb = bIn;
    rw = wIn;
    rb--;
    rw++;
}

int main()
{
    // NOT and TS
    bool b0 = invertFlag(true);
    bool b1 = invertFlag(false);
    bool lt0 = isLessBool(3, 9);
    bool lt1 = isLessBool(9, 3);
    g_out += (b0 ? "1" : "0") + (b1 ? "1" : "0") + (lt0 ? "1" : "0") + (lt1 ? "1" : "0") + "\n";

    // CpyVtoG4, INCi16, DECi8, INCf/DECf, INCd/DECd, INCi64/DECi64, WRTV1/2, RDR1/2
    writeGlobals(17);
    NarrowHolder nh;
    nh.b = -20;
    nh.ub = 210;
    nh.w = -400;
    nh.uw = 40000;
    nh.b--;
    nh.w++;
    nh.f++;
    nh.f--;
    nh.d++;
    nh.d--;
    nh.big++;
    nh.big--;
    int8 lb = nh.b;
    int16 lw = nh.w;
    int8 lbOut = 0;
    int16 lwOut = 0;
    touchNarrowRefs(lb, lw, lbOut, lwOut);
    g_out += itos(g_direct4) + "," + itos(int(g_i8)) + "," + itos(int(g_i16)) + "," +
             itos(int(nh.b)) + "," + itos(int(nh.ub)) + "," + itos(int(nh.w)) + "," + itos(int(nh.uw)) + "," +
             itos(int(lbOut)) + "," + itos(int(lwOut)) + "," + ftos(nh.f) + "," + dtos(nh.d) + "," + i64tos(nh.big) + "\n";

    // 64-bit conversions, BNOT64, CMPi64, CMPu64 across sign/high-bit boundaries
    int64 min64 = -9223372036854775807 - 1;
    int64 max64 = 9223372036854775807;
    uint64 highU = 18000000000000000000;
    uint64 lowU = 5;
    g_out += test64ConversionsAndCmp(-12345, 3500000000, -123.75f, 9876543210.5, min64, max64, highU, lowU) + "\n";
    g_out += test64ConversionsAndCmp(77, 42, 42.5f, -42.5, max64, max64, lowU, lowU) + "\n";

    // MODf, MODd, SUBIf, POWu, POWf, POWd, POWdi, POWi64, POWu64
    g_out += testFloatAndPow(17.5f, 4.0f, -23.75, 5.5, 3, 3, 5, -3, 5, 2, 40) + "\n";

    // PshNull, ChkRefS (valid + null caught), ChkNullS (valid + null caught)
    g_out += itos(acceptNullable(null)) + "," + itos(acceptNullable(makeNullHandle(true))) + "," +
             itos(acceptNullable(makeNullHandle(false))) + "\n";

    array<CheckNode@> nodes = {CheckNode(19), null};
    g_out += itos(nodes[0].val) + "\n";
    try
    {
        int bad = nodes[1].val;
        g_out += "chkrefs-miss:" + itos(bad) + "\n";
    }
    catch
    {
        g_out += "chkrefs-caught\n";
    }

    CheckNode@ validH = CheckNode(28);
    CheckNode@ nullH = null;
    g_out += itos(readByValueRef(validH)) + "," + itos(readByInOutRef(validH)) + "\n";
    try
    {
        int bad2 = readByValueRef(nullH);
        g_out += "chknullv-miss:" + itos(bad2) + "\n";
    }
    catch
    {
        g_out += "chknullv-caught\n";
    }
    try
    {
        int bad3 = readByInOutRef(nullH);
        g_out += "chknulls-miss:" + itos(bad3) + "\n";
    }
    catch
    {
        g_out += "chknulls-caught\n";
    }

    // Arithmetic exception completeness: unsigned/64-bit div/mod 0, INT32_MIN%-1, INT64_MIN%-1, MODf/MODd 0/-0
    int caught = 0;
    try { uint z = 0; uint r = 10 / z; g_out += utos(r); } catch { caught += 1; }
    try { uint z = 0; uint r = 10 % z; g_out += utos(r); } catch { caught += 2; }
    try { int64 z = 0; int64 r = 10 % z; g_out += i64tos(r); } catch { caught += 4; }
    try { uint64 z = 0; uint64 r = 10 / z; g_out += u64tos(r); } catch { caught += 8; }
    try { uint64 z = 0; uint64 r = 10 % z; g_out += u64tos(r); } catch { caught += 16; }
    try { int m = -2147483647 - 1; int n = -1; int r = m % n; g_out += itos(r); } catch { caught += 32; }
    try { int64 m = min64; int64 n = -1; int64 r = m % n; g_out += i64tos(r); } catch { caught += 64; }
    try { float z = 0.0f; float r = 5.5f % z; g_out += ftos(r); } catch { caught += 128; }
    try { double z = -0.0; double r = 5.5 % z; g_out += dtos(r); } catch { caught += 256; }
    try { uint a = 100000; uint e = 4; uint r = a ** e; g_out += utos(r); } catch { caught += 512; }
    try { int64 a = 1000000; int64 e = 5; int64 r = a ** e; g_out += i64tos(r); } catch { caught += 1024; }
    g_out += "excMask=" + itos(caught) + "\n";

    return caught;
}
