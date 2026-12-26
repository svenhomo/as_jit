string g_out;

class Animal
{
    int id;
    Animal(int i) { id = i; }
    int kind() const { return 1; }
}

class Dog : Animal
{
    int barkPower;
    Dog(int i, int p) { super(i); barkPower = p; }
    int kind() const override { return 2; }
}

class Cat : Animal
{
    Cat(int i) { super(i); }
    int kind() const override { return 3; }
}

int main()
{
    Dog@ d = Dog(10, 5);
    Animal@ a = @d;
    Animal@ same = @d;
    Animal@ nilHandle = null;

    g_out += (a is same ? "same\n" : "diff\n");
    g_out += (a !is nilHandle ? "nonnull\n" : "null\n");

    Dog@ downOk = cast<Dog>(a);
    Cat@ downBad = cast<Cat>(a);
    Dog@ downNull = cast<Dog>(nilHandle);

    g_out += (downOk !is null ? itos(downOk.id + downOk.barkPower) : "bad") + "\n";
    g_out += (downBad is null ? "cat-null\n" : "cat-bad\n");
    g_out += (downNull is null ? "nil-null\n" : "nil-bad\n");

    // Reassignment & ref copy chain
    Animal@ h1 = Dog(1, 2);
    Animal@ h2 = Cat(3);
    @h1 = @h2;
    g_out += itos(h1.id) + "," + itos(h1.kind()) + "\n";
    return downOk.id + h1.id;
}
