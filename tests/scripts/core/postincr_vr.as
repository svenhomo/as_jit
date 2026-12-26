string g_out;

string char_fn(int n) { return "x"; }
int byte_fn() { return 65; }

class Holder
{
    int count = 3;
    int take() { return count--; }
}

string read_string(int len)
{
    string ret = "";
    while (len-- > 0)
    {
        int b = byte_fn();
        if (b == 0) break;
        ret += char_fn(b);
    }
    while (len-- > 0)
        byte_fn();
    return ret;
}

int sum_to(int n)
{
    int sum = 0;
    while (n-- > 0)
        sum++;
    return sum;
}

int main()
{
    g_out = read_string(4) + "\n";
    g_out += itos(sum_to(10)) + "\n";

    array<int> arr = {11, 22, 33};
    int i = 1;
    g_out += itos(arr[i++]) + "\n";
    g_out += itos(i) + "\n";

    Holder h;
    g_out += itos(h.take()) + "," + itos(h.take()) + "," + itos(h.count) + "\n";
    return 0;
}
