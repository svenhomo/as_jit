string g_out;

// Custom script container implementing AngelScript 2.38+ foreach iterator protocol
class Range
{
    int startVal;
    int endVal;

    Range(int s, int e)
    {
        startVal = s;
        endVal = e;
    }

    int opForBegin() const { return startVal; }
    bool opForEnd(int it) const { return it >= endVal; }
    int opForNext(int it) const { return it + 1; }
    int opForValue0(int it) const { return it * it; }
    int opForValue1(int it) const { return it; }
}

int main()
{
    // 1. array<int> single-var & dual-var (value + index) foreach
    array<int> nums = {3, 6, 9, 12, 15};
    int sum = 0;
    foreach (int v : nums)
    {
        sum += v;
    }

    int weighted = 0;
    foreach (auto v, auto idx : nums)
    {
        if (idx == 2) continue;
        if (idx == 4) break;
        weighted += v * int(idx + 1);
    }

    // 2. array<string> foreach
    array<string> words = {"as", "jit", "239"};
    string joined = "";
    foreach (string w : words)
    {
        joined += "[" + w + "]";
    }

    // 3. empty array foreach (must execute 0 iterations)
    array<int> empty;
    int emptyHits = 0;
    foreach (int v : empty)
    {
        emptyHits += v + 1;
    }

    // 4. custom script iterator class with value + index
    Range rng(1, 6);
    int customSum = 0;
    foreach (int sq, int raw : rng)
    {
        customSum += sq + raw;
    }

    // 5. nested foreach
    array<array<int>> matrix = {{1, 2}, {3, 4}, {5, 6}};
    int gridSum = 0;
    foreach (auto row : matrix)
    {
        foreach (int cell : row)
        {
            gridSum += cell;
        }
    }

    g_out += itos(sum) + "," + itos(weighted) + "," + joined + "\n";
    g_out += itos(emptyHits) + "," + itos(customSum) + "," + itos(gridSum) + "\n";
    return sum + weighted + customSum + gridSum;
}
