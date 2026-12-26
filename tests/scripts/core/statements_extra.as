string g_out;

int main()
{
    int count = 0;
    int value = 0;
    do
    {
        count++;
        value += count;
    } while (count < 5);

    int shadowed = 10;
    {
        int shadowedInner = 20;
        {
            int nested = shadowed + shadowedInner;
            value += nested;
        }
    }

    int multi = 0;
    for (int i = 0, j = 10; i < 5; i++, j -= 2)
    {
        multi += i * j;
    }

    int labeled = 0;
    for (int r = 0; r < 4; r++)
    {
        for (int c = 0; c < 4; c++)
        {
            if (c == 2) continue;
            if (r == 3 && c == 1) break;
            labeled += r * 10 + c;
        }
    }

    g_out += itos(value) + "," + itos(multi) + "," + itos(labeled) + "\n";
    return value + multi + labeled;
}
