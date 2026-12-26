string g_out;
int g_destroyed = 0;

class GcNode
{
    int id;
    GcNode@ next;

    GcNode(int i) { id = i; }
    ~GcNode() { g_destroyed++; }
}

int stressRefCountWithGc()
{
    int acc = 0;
    GcNode@ keep = GcNode(1);
    weakref<GcNode> weakKeep(keep);

    for (int i = 0; i < 120; i++)
    {
        // Trigger incremental GC steps so gcFlag becomes non-zero on live objects!
        if ((i & 3) == 0) RunGCStep();

        // Create transient 2-node cycle
        GcNode@ a = GcNode(i);
        GcNode@ b = GcNode(i + 1000);
        @a.next = @b;
        @b.next = @a;

        // RefCpyV (span=3), self-assignment, and handle moves under active gcFlag
        GcNode@ alias = @a;
        @alias = @alias; // self-assignment fast path
        @alias = @keep;  // overwrite non-null with non-null (AddRef + Release)
        @alias = null;   // Release slow/fast path

        // Temporary handle move (span=4)
        GcNode@ moved = GcNode(i + 2000);
        acc += moved.id & 15;
        @moved = GcNode(i + 3000);
        acc += moved.id & 15;
    }

    GcNode@ alive = weakKeep.get();
    acc += (alive !is null ? alive.id : -100);
    @alive = null;
    @keep = null;

    // Weakref must expire immediately when last strong ref is dropped
    GcNode@ expired = weakKeep.get();
    acc += (expired is null ? 1000 : -999);
    return acc;
}

int main()
{
    int res = stressRefCountWithGc();
    RunGC();
    g_out += itos(res) + "," + itos(g_destroyed) + "\n";
    return res + g_destroyed;
}
