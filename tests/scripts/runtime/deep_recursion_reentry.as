string g_out;

// Deep recursion > kDefaultMaxDirectCallDepth (128) with multi-type args to exercise stack block expansion
int64 deepRecurse(int depth, int64 acc, double scale, int tag)
{
    if (depth <= 0)
    {
        return acc + int64(scale) + tag;
    }
    int localPad0 = depth * 3;
    int localPad1 = tag ^ depth;
    int64 next = deepRecurse(depth - 1, acc + (depth & 7), scale + 0.5, (tag + 1) & 15);
    return next + ((localPad0 + localPad1) & 3);
}

// Reentrant script target invoked via C++ ctx->PushState()/PopState()
int reentrant_target(int x)
{
    int acc = 0;
    for (int i = 0; i < 80; i++)
    {
        acc += (i ^ x) & 15;
    }
    return acc + x * 2;
}

int main()
{
    // 1. Depth 160 recursion (> 128 direct-call depth limit)
    int64 r = deepRecurse(160, 0, 1.0, 5);
    g_out += i64tos(r) + "\n";

    // 2. Reentrant calls from inside a hot loop (verifies cached locals survive PushState/PopState)
    int outerSum = 0;
    int liveA = 17;
    double liveD = 2.5;
    for (int i = 0; i < 40; i++)
    {
        liveA += 1;
        liveD += 0.25;
        outerSum += ReenterCallback(i) + liveA;
    }
    g_out += itos(outerSum) + "," + itos(liveA) + "," + dtos(liveD) + "\n";
    return int(r & 0x7FFFFFFF) + outerSum;
}
