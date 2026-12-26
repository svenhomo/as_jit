string g_out;

external shared interface IExternalCounter;
external shared class ExternalCounter;
external shared int sharedCompute(int x);

int main()
{
    ExternalCounter counter(10);
    IExternalCounter@ h = @counter;
    int a = h.step(5);
    int b = h.step(7);
    int c = sharedCompute(4);
    g_out += itos(a) + "," + itos(b) + "," + itos(c) + "\n";
    return a + b + c;
}
