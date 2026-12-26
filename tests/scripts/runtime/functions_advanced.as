string g_out;

funcdef int BinaryOp(int, int);
funcdef int UnaryOp(int);

class Multiplier
{
    int factor;
    Multiplier(int f) { factor = f; }
    int apply(int v) const { return v * factor; }
}

int applyTwice(UnaryOp@ fn, int v)
{
    return fn(fn(v));
}

int addInts(int a, int b) { return a + b; }

int main()
{
    BinaryOp@ addFn = @addInts;
    BinaryOp@ lam = function(a, b) { return a * b + 1; };

    int r1 = addFn(4, 5);
    int r2 = lam(4, 5);

    Multiplier m(3);
    UnaryOp@ del = UnaryOp(m.apply);
    int r3 = applyTwice(del, 2);

    // Hot loop exercising indirect CallPtr IC & PGO devirtualization
    int acc = 0;
    for (int i = 0; i < 400; i++)
    {
        acc += del(i & 7);
    }

    g_out += itos(r1) + "," + itos(r2) + "," + itos(r3) + "," + itos(acc) + "\n";
    return r1 + r2 + r3 + acc;
}
