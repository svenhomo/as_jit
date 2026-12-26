string g_out;

import int importedAdd(int a, int b) from "imports_provider";

int main()
{
    int sum = 0;
    for (int i = 0; i < 10; i++)
        sum += importedAdd(i, 3);
    g_out += itos(sum) + "\n";
    return sum;
}
