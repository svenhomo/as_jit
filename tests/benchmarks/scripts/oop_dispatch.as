interface ITransform
{
    int apply(int x) const;
}

class LinearTransform : ITransform
{
    int a;
    int b;
    LinearTransform(int pa, int pb) { a = pa; b = pb; }
    int apply(int x) const { return x * a + b; }
}

int runDispatch(ITransform@ tr, int count)
{
    int acc = 0;
    for (int i = 0; i < count; i++)
    {
        acc = (acc + tr.apply(i & 255)) & 0x3FFFFFFF;
    }
    return acc;
}

int main()
{
    LinearTransform t(3, 7);
    return runDispatch(@t, 1000000);
}
