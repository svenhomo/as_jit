string g_out;
int g_nodesDestroyed = 0;

class CycleNode
{
    int id;
    CycleNode@ next;

    CycleNode(int i) { id = i; }
    ~CycleNode() { g_nodesDestroyed++; }
}

weakref<CycleNode> makeCycle()
{
    CycleNode@ a = CycleNode(1);
    CycleNode@ b = CycleNode(2);
    @a.next = @b;
    @b.next = @a;
    weakref<CycleNode> w(a);
    return w;
}

int main()
{
    weakref<CycleNode> w = makeCycle();
    CycleNode@ alive = w.get();
    g_out += (alive !is null ? "before-alive:" + itos(alive.id) : "before-dead") + "\n";
    @alive = null;

    RunGC();

    CycleNode@ after = w.get();
    g_out += (after is null ? "after-collected" : "after-leaked") + "\n";
    g_out += "destroyed=" + itos(g_nodesDestroyed) + "\n";
    return g_nodesDestroyed;
}
