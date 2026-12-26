string g_out;

class Leaf
{
    int x = 11;
}

class Composite
{
    Leaf a;
    Leaf@ b = Leaf();
    int c = 22;
}

int main()
{
    PoisonStack();
    Composite comp;
    g_out += itos(comp.a.x + comp.b.x + comp.c) + "\n";
    return comp.a.x + comp.b.x + comp.c;
}
