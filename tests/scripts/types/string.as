string g_out;

int main()
{
    string a = "hello";
    string b = " world";
    string c = a + b;
    g_out += c + "\n";
    g_out += itos(int(c.length())) + "\n";
    g_out += c.substr(6, 5) + "\n";

    array<string> parts = {"alpha", "beta", "gamma"};
    string joined = "";
    for (uint i = 0; i < parts.length(); i++)
    {
        if (i > 0) joined += "-";
        joined += parts[i];
    }
    g_out += joined + "\n";
    return int(c.length());
}
