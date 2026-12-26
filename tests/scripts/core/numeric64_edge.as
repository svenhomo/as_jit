string g_out;

int main()
{
    // 64-bit shifts across 0, 1, 31, 32, 33, 63 boundaries (regression for x86 32-bit split shifts)
    int64 s = -0x0123456789ABCDEF;
    uint64 u = 0xFEDCBA9876543210;
    array<int> counts = {0, 1, 7, 31, 32, 33, 48, 63};
    for (uint i = 0; i < counts.length(); i++)
    {
        int c = counts[i];
        g_out += i64tos(s << c) + "," + i64tos(s >> c) + "," + u64tos(u >>> c) + "\n";
    }

    // 64-bit signed & unsigned div/mod
    int64 a64 = -9000000000000000000;
    int64 b64 = 123456789;
    g_out += i64tos(a64 / b64) + "," + i64tos(a64 % b64) + "\n";
    uint64 ua64 = 18000000000000000000;
    uint64 ub64 = 987654321;
    g_out += u64tos(ua64 / ub64) + "," + u64tos(ua64 % ub64) + "\n";

    // INT64_MIN / -1 overflow & 64-bit divide by zero
    try
    {
        int64 min64 = -9223372036854775807 - 1;
        int64 neg1 = -1;
        int64 r = min64 / neg1;
        g_out += "unexpected:" + i64tos(r) + "\n";
    }
    catch
    {
        g_out += "caught-i64-ovf\n";
    }
    try
    {
        int64 z64 = 0;
        int64 r = a64 / z64;
        g_out += "unexpected:" + i64tos(r) + "\n";
    }
    catch
    {
        g_out += "caught-i64-div0\n";
    }

    // Float/double to unsigned conversions (AS 2.39+ negative + >2^31 / >2^63 semantics)
    float fn = -5.75f;
    float fp = 3000000000.0f;
    double dn = -42.25;
    double dp = 3500000000.0;
    double dBig = 1.2e19; // > 2^63, < 2^64
    g_out += utos(uint(fn)) + "," + utos(uint(fp)) + "\n";
    g_out += utos(uint(dn)) + "," + utos(uint(dp)) + "\n";
    g_out += u64tos(uint64(fn)) + "," + u64tos(uint64(dn)) + "," + u64tos(uint64(dBig)) + "\n";

    // Unsigned to float/double conversions
    uint uMax = 4000000001;
    uint64 u64Big = 15000000000000000000;
    g_out += ftos(float(uMax)) + "," + dtos(double(uMax)) + "\n";
    g_out += ftos(float(u64Big)) + "," + dtos(double(u64Big)) + "\n";

    // IEEE-754 NaN comparisons & negative-zero division
    double zero = 0.0;
    double negZero = -zero;
    double nanVal = 0.0;
    try { nanVal = zero / zero; } catch { nanVal = 0.0; }
    // Construct quiet NaN via sqrt(-1.0) from scriptmath
    float fnan = sqrt(-1.0f);
    double dnan = sqrt(-1.0);
    g_out += (fnan == fnan ? "T" : "F");
    g_out += (fnan != fnan ? "T" : "F");
    g_out += (fnan < 1.0f ? "T" : "F");
    g_out += (fnan <= 1.0f ? "T" : "F");
    g_out += (fnan > 1.0f ? "T" : "F");
    g_out += (fnan >= 1.0f ? "T" : "F");
    g_out += (dnan == dnan ? "T" : "F");
    g_out += (dnan != dnan ? "T" : "F");
    g_out += (dnan < 0.0 ? "T" : "F");
    g_out += (dnan > 0.0 ? "T" : "F");
    g_out += "\n";

    try
    {
        float fnegz = -0.0f;
        float r = 1.0f / fnegz;
        g_out += "unexpected:" + ftos(r) + "\n";
    }
    catch
    {
        g_out += "caught-f-neg0\n";
    }
    try
    {
        double r = 1.0 / negZero;
        g_out += "unexpected:" + dtos(r) + "\n";
    }
    catch
    {
        g_out += "caught-d-neg0\n";
    }

    // 64-bit bitwise & negation
    int64 mask = ~int64(0xFF00FF00);
    g_out += i64tos(-(-a64)) + "," + i64tos((a64 & mask) ^ (b64 | 0x1234)) + "\n";
    return 0;
}
