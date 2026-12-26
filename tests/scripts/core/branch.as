string g_out;

int main()
{
    int sum = 0;
    for (int i = 0; i < 20; i++)
    {
        if (i % 2 == 0)
            sum += i;
        else if (i % 3 == 0)
            sum -= i;
        else
            sum += 1;
    }
    g_out += itos(sum) + "\n";

    int w = 10;
    int acc = 1;
    while (w > 0)
    {
        if (w == 5) { w--; continue; }
        if (w == 2) break;
        acc += w;
        w--;
    }
    g_out += itos(acc) + "\n";

    // Short-circuit evaluation
    int side = 0;
    bool c1 = (false && (++side > 0));
    bool c2 = (true || (++side > 0));
    bool c3 = (true && (++side > 0));
    bool c4 = (false || (++side > 0));
    g_out += (c1 ? "1" : "0") + (c2 ? "1" : "0") + (c3 ? "1" : "0") + (c4 ? "1" : "0") + ":" + itos(side) + "\n";

    // Nested ternary + float comparisons
    float fv = 3.5f;
    double dv = -2.25;
    g_out += (fv > 3.0f ? (dv < -2.0 ? "ok" : "no") : "bad") + "\n";
    return sum + acc;
}
