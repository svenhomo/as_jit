string g_out;

enum Color { Red = 0, Green = 1, Blue = 2, Yellow = 3 }

int denseSwitch(int k)
{
    switch (k)
    {
    case 0: return 10;
    case 1: return 20;
    case 2:
    case 3: return 35;
    case 4: return 40;
    case 5: return 50;
    case 6: return 60;
    case 7: return 70;
    default: return -1;
    }
}

int sparseNegativeSwitch(int k)
{
    int res = 0;
    switch (k)
    {
    case -100: res = 1; break;
    case -1:   res = 2; break;
    case 0:    res = 3; break;
    case 50:   res = 4; break;
    case 1000: res = 5; break;
    default:   res = 9; break;
    }
    return res;
}

int main()
{
    int total = 0;
    for (int i = -1; i <= 9; i++)
    {
        int r = denseSwitch(i);
        total += r;
        g_out += itos(r) + ",";
    }
    g_out += "\n";

    array<int> probes = {-100, -2, -1, 0, 50, 999, 1000};
    for (uint i = 0; i < probes.length(); i++)
    {
        int r = sparseNegativeSwitch(probes[i]);
        total += r;
        g_out += itos(r) + ",";
    }
    g_out += "\n";

    Color c = Blue;
    switch (c)
    {
    case Red:    total += 1; break;
    case Green:  total += 2; break;
    case Blue:   total += 300; break;
    case Yellow: total += 4; break;
    }
    g_out += itos(total) + "\n";
    return total;
}
