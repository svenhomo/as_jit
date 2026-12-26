string g_out;

typedef int32 MyInt;

namespace Outer
{
    namespace Inner
    {
        MyInt triple(MyInt x) { return x * 3; }
    }
}

// AS 2.37+ auto-generated copy constructor (no user constructors -> compiler synthesizes default + copy ctor)
class AutoCopyable
{
    int a = 15;
    string label = "hi";
}

// AS 2.37+ deleted default/copy constructor & assign
class NonCopyable
{
    int id;
    NonCopyable(int v) { id = v; }
    NonCopyable() delete;
    NonCopyable(const NonCopyable &in) delete;
    NonCopyable &opAssign(const NonCopyable &in) delete;
}

// opImplConv, opCast, opImplCast
class TargetVal
{
    int v;
    TargetVal(int x) { v = x; }
}

class WrapperObj
{
    int payload;
    TargetVal@ inner;

    WrapperObj(int p)
    {
        payload = p;
        @inner = TargetVal(p * 10);
    }

    int opImplConv() const { return payload; }
    TargetVal@ opCast() { return @inner; }
    const TargetVal@ opImplCast() const { return @inner; }
}

class OtherObj
{
    int k = 99;
}

int takeIntImplicit(int x) { return x + 5; }
int takeTargetConst(const TargetVal@ t) { return t is null ? -1 : t.v; }

int namedCalc(int a = 1, int b = 2, int c = 3)
{
    return a * 100 + b * 10 + c;
}

int main()
{
    // 1. AS 2.38+ variadic functions (typed + variable-type ?)
    int vs0 = var_sum();
    int vs1 = var_sum(9);
    int vs5 = 0;
    for (int i = 0; i < 80; i++)
    {
        vs5 += var_sum(1, 2, 3, 4, i & 7);
    }
    string joined = var_join("-", 42, "ok", 2.5, true);
    g_out += itos(vs0) + "," + itos(vs1) + "," + itos(vs5) + "|" + joined + "\n";

    // 2. AS 2.38+ template functions
    int tpI = tmpl_pick<int>(11, 22, true);
    double tpD = tmpl_pick<double>(1.5, 2.5, false);
    string tpS = tmpl_pick<string>("alpha", "beta", true);
    Vec2i v2(3, 4);
    int szI = tmpl_type_size<int>(tpI);
    int szV = tmpl_type_size<Vec2i>(v2);
    g_out += itos(tpI) + "," + dtos(tpD) + "," + tpS + "," + itos(szI) + "," + itos(szV) + "\n";

    // 3. AS 2.37+ auto copy ctor & = delete
    AutoCopyable ac1;
    ac1.a = 19;
    ac1.label = "copied";
    AutoCopyable ac2(ac1);
    NonCopyable nc(77);
    g_out += itos(ac2.a) + ":" + ac2.label + ":" + itos(nc.id) + "\n";

    // 4. opImplConv, opCast, opImplCast
    WrapperObj w(6);
    int implInt = takeIntImplicit(w);
    TargetVal@ explicitCast = cast<TargetVal>(w);
    int implHandleVal = takeTargetConst(w);
    g_out += itos(implInt) + "," + itos(explicitCast.v) + "," + itos(implHandleVal) + "\n";

    // 5. Named arguments, typedef, nested namespace, heredoc string
    MyInt n1 = namedCalc(c: 9, a: 4);
    MyInt n2 = Outer::Inner::triple(n1);
    string raw = """lineA
lineB""";
    g_out += itos(n1) + "," + itos(n2) + "," + itos(int(raw.length())) + "\n";

    // 6. Standard add-ons: ref@ (scripthandle), any (scriptany), grid<int> (scriptgrid)
    ref@ r = @w;
    WrapperObj@ unwrapped = cast<WrapperObj>(r);
    OtherObj@ wrongCast = cast<OtherObj>(r);
    g_out += (unwrapped !is null ? itos(unwrapped.payload) : "bad") + "," +
             (wrongCast is null ? "null" : "bad") + "\n";

    any box;
    box.store(1234);
    int anyI = 0;
    box.retrieve(anyI);
    box.store("hello-any");
    string anyS;
    box.retrieve(anyS);
    box.store(@w);
    WrapperObj@ anyW;
    box.retrieve(@anyW);
    g_out += itos(anyI) + "," + anyS + "," + (anyW !is null ? itos(anyW.payload) : "bad") + "\n";

    grid<int> g(3, 4);
    int gSum = 0;
    for (uint rIdx = 0; rIdx < g.width(); rIdx++)
    {
        for (uint cIdx = 0; cIdx < g.height(); cIdx++)
        {
            g[rIdx, cIdx] = int((rIdx + 1) * 10 + cIdx);
            gSum += g[rIdx, cIdx];
        }
    }
    g_out += itos(gSum) + "\n";

    return vs5 + tpI + implInt + n2 + gSum;
}
