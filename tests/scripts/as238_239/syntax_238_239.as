string g_out;

namespace MathTools
{
    enum SmallMode : int8
    {
        ModeNeg = -5,
        ModeZero = 0,
        ModePos = 12
    }

    enum WideFlags : int64
    {
        FlagLow  = 1,
        FlagHigh = 1099511627776 // 1 << 40
    }

    enum UnsignedCode : uint16
    {
        CodeA = 100,
        CodeB = 60000
    }

    int scale(int v) { return v * 4; }
}

using namespace MathTools;

interface IAction
{
    int run(int x) const;
}

mixin class ActionMixin : IAction
{
    int bias = 7;

    int run(int x) const
    {
        return x + bias;
    }
}

class CombinedAction : ActionMixin
{
    int factor;

    CombinedAction(int f)
    {
        factor = f;
    }

    int apply(int x) const
    {
        return run(x) * factor;
    }
}

int main()
{
    // using namespace + typed enums (int8, uint16, int64)
    SmallMode m = ModeNeg;
    WideFlags wf = FlagHigh;
    UnsignedCode uc = CodeB;

    int s = scale(int(m) + int(ModePos));
    WideFlags wlo = FlagLow;
    int64 big = int64(wf) + int64(wlo);
    int uval = int(uc);

    // mixin implementing interface
    CombinedAction act(3);
    IAction@ iface = @act;
    int r1 = iface.run(10);
    int r2 = act.apply(10);

    // Numeric literals with AS 2.38+ digit separators (dec, hex, binary, octal)
    int decVal = 1'000'000;
    int hexVal = 0x1A'2B;
    int binVal = 0b1011'0101;
    int octVal = 0o755;

    g_out += itos(int(m)) + "," + itos(s) + "," + i64tos(big) + "," + itos(uval) + "\n";
    g_out += itos(r1) + "," + itos(r2) + "," + itos(decVal + hexVal + binVal + octVal) + "\n";
    return s + r1 + r2;
}
