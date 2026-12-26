int main()
{
    const int limit = 200000;
    array<uint8> isComp(limit + 1, 0);
    int count = 0;
    for (int i = 2; i <= limit; i++)
    {
        if (isComp[i] == 0)
        {
            count++;
            if (i <= 450)
            {
                for (int j = i * i; j <= limit; j += i)
                    isComp[j] = 1;
            }
        }
    }
    return count;
}
