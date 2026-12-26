string g_out;
int g_destroyed = 0;

class Obj { int v; }

class Guard
{
    int id;
    Guard(int i) { id = i; }
    ~Guard() { g_destroyed += id; }
}

int deepLeaf(int mode)
{
    Guard g(100);
    if (mode == 1) RaiseError();
    if (mode == 2) { int z = 0; return 10 / z; }
    if (mode == 3) { int big = 50000; return big ** 2; }
    return 1;
}

int deepMid(int mode)
{
    Guard g(10);
    return deepLeaf(mode) + 1;
}

int deepTop(int mode)
{
    Guard g(1);
    return deepMid(mode) + 1;
}

int main()
{
    try { RaiseError(); g_out += "bad1\n"; } catch { g_out += "c1\n"; }

    try { Obj@ o = null; o.v = 5; g_out += "bad2\n"; } catch { g_out += "c2\n"; }

    int v = 0;
    try { v = 10; RaiseError(); v = 20; } catch { g_out += "v=" + itos(v) + "\n"; }

    try { int z = 0; int x = 42 / z; g_out += itos(x); } catch { g_out += "c-div0\n"; }

    try
    {
        int m = -2147483647 - 1;
        int n = -1;
        int x = m / n;
        g_out += itos(x);
    }
    catch { g_out += "c-ovf32\n"; }

    // Multi-frame unwinding across 3 nested script frames with destructors
    for (int mode = 1; mode <= 3; mode++)
    {
        try
        {
            deepTop(mode);
            g_out += "bad-deep\n";
        }
        catch
        {
            g_out += "deep-" + itos(mode) + ":" + itos(g_destroyed) + "\n";
        }
    }

    // Nested try/catch
    try
    {
        try { int z = 0; int q = 1 / z; g_out += itos(q); }
        catch { g_out += "inner\n"; }
        g_out += "outer-ok\n";
    }
    catch { g_out += "outer-bad\n"; }

    // Continue executing hot loop cleanly after exceptions
    int acc = 0;
    for (int i = 0; i < 50; i++) acc += i;
    g_out += "after=" + itos(acc) + "\n";
    return g_destroyed + acc;
}
