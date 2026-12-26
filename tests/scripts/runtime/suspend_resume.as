string g_out;

int stepHelper(int n)
{
    int acc = 0;
    for (int i = 1; i <= n; i++)
    {
        acc += i * 3;
    }
    return acc;
}

int main()
{
    int total = 0;
    for (int i = 1; i <= 25; i++)
    {
        total += stepHelper(i);
    }
    g_out += itos(total) + "\n";
    return total;
}
