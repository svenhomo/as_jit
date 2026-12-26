string g_out;

class Point
{
    int x;
    int y;

    Point(int px = 1, int py = 2)
    {
        x = px;
        y = py;
    }

    int manhattan() const
    {
        return (x < 0 ? -x : x) + (y < 0 ? -y : y);
    }

    void shift(int dx, int dy)
    {
        x += dx;
        y += dy;
    }
}

class Point3D : Point
{
    int z;

    Point3D(int px, int py, int pz)
    {
        super(px, py);
        z = pz;
    }

    int sum() const
    {
        return x + y + z;
    }
}

int main()
{
    Point p0;
    Point p1(3, -4);
    p1.shift(2, 1);
    Point3D p3(4, 5, 6);

    g_out += itos(p0.manhattan()) + "," + itos(p1.manhattan()) + "," + itos(p3.sum()) + "\n";
    return p0.manhattan() + p1.manhattan() + p3.sum();
}
