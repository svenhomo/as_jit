string g_out;
int g_counter = 10;
const int g_const = 7;
float g_scale = 2.5f;
int64 g_wide = 5000000000;
array<int> g_arr = {2, 4, 6, 8};

class GlobalBox
{
    int x = 42;
}
GlobalBox@ g_box = GlobalBox();

int bump(int delta)
{
    g_counter += delta;
    return g_counter;
}

int main()
{
    g_counter = 20;
    int a = bump(5);
    int b = g_counter++;
    g_scale *= 2.0f;
    g_wide += 123456;
    int sum = 0;
    for (uint i = 0; i < g_arr.length(); i++) sum += g_arr[i];

    g_out += itos(a) + "," + itos(b) + "," + itos(g_counter) + "," + itos(g_const) + "\n";
    g_out += ftos(g_scale) + "," + i64tos(g_wide) + "," + itos(sum) + "," + itos(g_box.x) + "\n";
    return g_counter + sum;
}
