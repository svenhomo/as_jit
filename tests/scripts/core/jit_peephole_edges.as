string g_out;

// 1. Fused CMPf / CMPd / CMPIf branch tests across NaN, -0.0, +0.0, normal values, inside hot cached-FP loops
int classifyFloatBranches(float a, float b)
{
    int mask = 0;
    if (a == b) mask |= 1;
    if (a != b) mask |= 2;
    if (a < b)  mask |= 4;
    if (a <= b) mask |= 8;
    if (a > b)  mask |= 16;
    if (a >= b) mask |= 32;
    if (a == 0.0f) mask |= 64;
    if (a < 0.0f)  mask |= 128;
    if (a > 0.0f)  mask |= 256;
    if (!(a < b))  mask |= 512;
    return mask;
}

int classifyDoubleBranches(double a, double b)
{
    int mask = 0;
    if (a == b) mask |= 1;
    if (a != b) mask |= 2;
    if (a < b)  mask |= 4;
    if (a <= b) mask |= 8;
    if (a > b)  mask |= 16;
    if (a >= b) mask |= 32;
    if (!(a <= b)) mask |= 64;
    if (!(a == b)) mask |= 128;
    return mask;
}

// Hot loop keeping float/double cached in XMM/VFP across fused CMPf/CMPd/CMPIf and Lazy Flush calls
double hotCachedFpLoop(int n, float fseed, double dseed, int64 i64seed, int &in inRef, int &out outRef)
{
    float fa = fseed;
    double da = dseed;
    double db = 1.5;
    int64 s64 = i64seed;
    int hits = 0;

    for (int i = 0; i < n; i++)
    {
        fa += 0.25f;
        da += 0.125;
        db = db * 1.001 + 0.01;
        s64 += i;

        if (fa > 10.0f)
        {
            fa -= 5.0f;
            hits += 1;
        }
        if (da > db)
        {
            hits += 2;
        }
        if (i % 16 == 0)
        {
            // Force Lazy Flush across scalar host call while Float64/Int64/Int32 caches are dirty
            da += host_f64_1(double(i & 7)) * 0.01;
            hits += add2(i & 3, 1);
        }
    }
    outRef = inRef + hits + int(s64 & 1023);
    return da + db + double(fa);
}

// 2. Small inlineable script bodies: float/double math, internal branches, and LoadVObjR
float inlineFloatMix(float x, float y)
{
    float s = x * 2.0f + y - 0.5f;
    return s;
}

double inlineDoubleMix(double a, double b)
{
    return a * b + a - b;
}

int inlineClamp(int v, int lo, int hi)
{
    if (v < lo) return lo;
    if (v > hi) return hi;
    return v;
}

int inlineVecScore(const Vec2i &in v, int scale)
{
    return v.x * scale + v.y;
}

// 3. Hot dense (>=5 cases) and small (<5 cases) JMPP switches with out-of-range/negative selectors
int hotSwitchLoop(int n)
{
    int acc = 0;
    for (int i = -3; i < n; i++)
    {
        int k = (i % 10) - 1;
        switch (k)
        {
        case 0: acc += 11; break;
        case 1: acc += 22; break;
        case 2: acc += 33; break;
        case 3: acc += 44; break;
        case 4: acc += 55; break;
        case 5: acc += 66; break;
        case 6: acc += 77; break;
        default: acc += 3; break;
        }
        int s = i & 3;
        switch (s)
        {
        case 0: acc += 1; break;
        case 1: acc += 2; break;
        case 2: acc += 4; break;
        default: acc += 8; break;
        }
    }
    return acc;
}

// 4. CallPtr to system function (triggers PGO IndirectDevirtFastSys) + polymorphic switch
funcdef int IntBinOp(int, int);

int scriptSubOp(int a, int b)
{
    return a - b;
}

int runSysFuncPtr(IntBinOp@ fn, int n)
{
    int acc = 0;
    for (int i = 0; i < n; i++)
    {
        acc += fn(i & 15, 3);
    }
    return acc;
}

int main()
{
    float fnan = sqrt(-1.0f);
    double dnan = sqrt(-1.0);
    float fneg0 = -0.0f;
    double dneg0 = -0.0;

    // Run enough iterations so classifyFloatBranches / classifyDoubleBranches reach Tier 2 as well
    int fmNan = 0, fmZ = 0, fmOrd = 0;
    int dmNan = 0, dmZ = 0, dmOrd = 0;
    for (int i = 0; i < 80; i++)
    {
        fmNan = classifyFloatBranches(fnan, 1.0f) ^ classifyFloatBranches(fnan, fnan);
        fmZ   = classifyFloatBranches(fneg0, 0.0f);
        fmOrd = classifyFloatBranches(-2.5f, 3.5f);
        dmNan = classifyDoubleBranches(dnan, 0.0) ^ classifyDoubleBranches(dnan, dnan);
        dmZ   = classifyDoubleBranches(dneg0, 0.0);
        dmOrd = classifyDoubleBranches(4.5, -1.25);
    }
    g_out += itos(fmNan) + "," + itos(fmZ) + "," + itos(fmOrd) + "|" +
             itos(dmNan) + "," + itos(dmZ) + "," + itos(dmOrd) + "\n";

    // Cached FP + param register caching + Lazy Flush
    int io = 10;
    int outv = 0;
    double fpRes = hotCachedFpLoop(120, 1.25f, 2.5, 100000, io, outv);
    g_out += dtos(fpRes) + "," + itos(io) + "," + itos(outv) + "\n";

    // Inline script bodies in hot loop
    float fSum = 0.0f;
    double dSum = 0.0;
    int iSum = 0;
    Vec2i v(3, 7);
    for (int i = 0; i < 120; i++)
    {
        fSum += inlineFloatMix(float(i & 7), 0.25f);
        dSum += inlineDoubleMix(double(i & 7), 1.5);
        iSum += inlineClamp(i - 20, 0, 50) + inlineVecScore(v, i & 3);
    }
    g_out += ftos(fSum) + "," + dtos(dSum) + "," + itos(iSum) + "\n";

    // Hot JMPP switch
    int sw = hotSwitchLoop(150);
    g_out += itos(sw) + "\n";

    // CallPtr -> system function PGO IndirectDevirtFastSys, then re-dispatch to another sys fn & script fn
    IntBinOp@ fAdd = @add2;
    IntBinOp@ fMul = @mul2i;
    IntBinOp@ fSub = @scriptSubOp;
    int p1 = runSysFuncPtr(fAdd, 150);
    int p2 = runSysFuncPtr(fMul, 20);
    int p3 = runSysFuncPtr(fSub, 20);
    g_out += itos(p1) + "," + itos(p2) + "," + itos(p3) + "\n";

    return sw + iSum + p1 + p2 + p3;
}
