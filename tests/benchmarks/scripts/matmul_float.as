int main()
{
    const int N = 48;
    array<float> a(N * N);
    array<float> b(N * N);
    array<float> c(N * N, 0.0f);

    for (int i = 0; i < N * N; i++)
    {
        a[i] = float((i * 17) & 31) * 0.125f;
        b[i] = float((i * 31) & 31) * 0.0625f;
    }

    for (int i = 0; i < N; i++)
    {
        int row = i * N;
        for (int k = 0; k < N; k++)
        {
            float aik = a[row + k];
            int brow = k * N;
            for (int j = 0; j < N; j++)
            {
                c[row + j] += aik * b[brow + j];
            }
        }
    }

    float sum = 0.0f;
    for (int i = 0; i < N * N; i++) sum += c[i];
    return int(sum);
}
