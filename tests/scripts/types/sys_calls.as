string g_out;

int main()
{
    int a = add2(19, 23);
    int64 b = add64(3000000000, 4000000000);
    float c = mul2f(2.5f, 4.0f);
    double d = mul2d(1.25, 8.0);
    int acc = 5;
    accumulate(acc, 10);
    accumulate(acc, 15);

    g_out += itos(a) + "\n";
    g_out += i64tos(b) + "\n";
    g_out += ftos(c) + "\n";
    g_out += dtos(d) + "\n";
    g_out += itos(acc) + "\n";
    return a + acc;
}
