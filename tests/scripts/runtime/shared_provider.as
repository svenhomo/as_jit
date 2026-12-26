shared interface IExternalCounter
{
    int step(int delta);
}

shared class ExternalCounter : IExternalCounter
{
    int value;

    ExternalCounter(int initial)
    {
        value = initial;
    }

    int step(int delta)
    {
        value += delta;
        return value;
    }
}

shared int sharedCompute(int x)
{
    return x * 3 + 1;
}
