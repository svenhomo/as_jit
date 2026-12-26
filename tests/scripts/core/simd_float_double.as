string g_out;

float runFloat8Loop(int reps)
{
    float a0 = 1.0f, a1 = 2.0f, a2 = 3.0f, a3 = 4.0f;
    float a4 = 5.0f, a5 = 6.0f, a6 = 7.0f, a7 = 8.0f;
    float b0 = 0.25f, b1 = 0.5f, b2 = 0.75f, b3 = 1.0f;
    float b4 = 1.25f, b5 = 1.5f, b6 = 1.75f, b7 = 2.0f;

    for (int i = 0; i < reps; i++)
    {
        a0 += b0; a1 += b1; a2 += b2; a3 += b3;
        a4 += b4; a5 += b5; a6 += b6; a7 += b7;

        a0 *= 1.001f; a1 *= 1.001f; a2 *= 1.001f; a3 *= 1.001f;
        a4 *= 1.001f; a5 *= 1.001f; a6 *= 1.001f; a7 *= 1.001f;

        a0 -= b0; a1 -= b1; a2 -= b2; a3 -= b3;
        a4 -= b4; a5 -= b5; a6 -= b6; a7 -= b7;

        a0 += 0.5f; a1 += 0.5f; a2 += 0.5f; a3 += 0.5f;
        a4 += 0.5f; a5 += 0.5f; a6 += 0.5f; a7 += 0.5f;
    }
    return a0 + a1 + a2 + a3 + a4 + a5 + a6 + a7;
}

double runDouble4Loop(int reps)
{
    double d0 = 1.5, d1 = 2.5, d2 = 3.5, d3 = 4.5;
    double e0 = 0.25, e1 = 0.5, e2 = 0.75, e3 = 1.0;

    for (int i = 0; i < reps; i++)
    {
        d0 += e0; d1 += e1; d2 += e2; d3 += e3;
        d0 *= e0; d1 *= e1; d2 *= e2; d3 *= e3;
        d0 -= e0; d1 -= e1; d2 -= e2; d3 -= e3;
    }
    return d0 + d1 + d2 + d3;
}

int main()
{
    float sf = runFloat8Loop(250);
    double sd = runDouble4Loop(4);
    g_out += ftos(sf) + "\n";
    g_out += dtos(sd) + "\n";
    return int(sf);
}
