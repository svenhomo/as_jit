class Pair
{
    int x;
    int y;

    Pair(int px, int py)
    {
        x = px;
        y = py;
    }
}

int main()
{
    int sum = 0;
    for (int i = 0; i < 300000; i++)
    {
        Pair@ p = Pair(i & 63, (i + 7) & 63);
        sum += p.x + p.y;
    }
    return sum;
}
