string g_out;

int main()
{
    array<array<int>> mat = {
        {1, 2, 3},
        {4, 5, 6},
        {7, 8, 9}
    };
    int sum = 0;
    for (uint r = 0; r < mat.length(); r++)
    {
        for (uint c = 0; c < mat[r].length(); c++)
        {
            sum += mat[r][c] * int(r + 1);
        }
    }

    dictionary dict = {
        {'one', 10},
        {'two', 20},
        {'three', 30},
        {'name', 'asjit'}
    };
    int v1 = 0, v2 = 0, v3 = 0;
    string nm;
    dict.get('one', v1);
    dict.get('two', v2);
    dict.get('three', v3);
    dict.get('name', nm);

    g_out += itos(sum) + "\n";
    g_out += itos(v1 + v2 + v3) + ":" + nm + "\n";
    return sum + v1 + v2 + v3;
}
