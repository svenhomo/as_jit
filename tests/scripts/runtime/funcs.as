string g_out;

int fib(int n)
{
    if (n <= 1) return n;
    return fib(n - 1) + fib(n - 2);
}

bool isEven(int n)
{
    if (n == 0) return true;
    return isOdd(n - 1);
}

bool isOdd(int n)
{
    if (n == 0) return false;
    return isEven(n - 1);
}

void computePair(int a, int b, int &out sum, int &out diff)
{
    sum = a + b;
    diff = a - b;
}

int withDefaults(int a, int b = 10, int c = 20)
{
    return a + b * 2 + c * 3;
}

int overloaded(int x) { return x + 1; }
int overloaded(int x, int y) { return x * y; }

int main()
{
    g_out += itos(fib(10)) + "\n";
    g_out += (isEven(12) ? "even" : "odd") + "," + (isOdd(11) ? "odd" : "even") + "\n";
    int x = 0, y = 0;
    computePair(9, 3, x, y);
    g_out += itos(x) + "," + itos(y) + "\n";
    g_out += itos(withDefaults(1)) + "," + itos(withDefaults(1, 2)) + "," + itos(withDefaults(1, 2, 3)) + "\n";
    g_out += itos(overloaded(5)) + "," + itos(overloaded(5, 6)) + "\n";
    return fib(10) + x + y;
}
