class Body
{
    double x, y, z;
    double vx, vy, vz;
    double mass;

    Body(double px, double py, double pz, double dvx, double dvy, double dvz, double m)
    {
        x = px; y = py; z = pz;
        vx = dvx; vy = dvy; vz = dvz;
        mass = m;
    }
}

int main()
{
    array<Body@> bodies = {
        Body(0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 39.47841760435743),
        Body(4.8414314424647209, -1.1603200440274284, -0.10362204447112311,
             0.6063263929958320, 2.8119868449162600, -0.02521836165988763, 0.03769367487038949),
        Body(8.3433667182445799, 4.1247985641243048, -0.40352341711432138,
             -1.0107743461787924, 1.8256623712304119, 0.00841576137658415, 0.01128632613196876),
        Body(12.894369562139131, -15.111151401698631, -0.22330757889265573,
             1.0827910064415354, 0.8687130181696082, -0.01083263740136363, 0.00172372405705971)
    };

    const double dt = 0.01;
    const uint n = bodies.length();
    for (int step = 0; step < 30000; step++)
    {
        for (uint i = 0; i < n; i++)
        {
            Body@ bi = bodies[i];
            for (uint j = i + 1; j < n; j++)
            {
                Body@ bj = bodies[j];
                double dx = bi.x - bj.x;
                double dy = bi.y - bj.y;
                double dz = bi.z - bj.z;
                double d2 = dx * dx + dy * dy + dz * dz;
                double dist = sqrt(d2);
                double mag = dt / (d2 * dist);
                double mi = bi.mass * mag;
                double mj = bj.mass * mag;
                bi.vx -= dx * mj; bi.vy -= dy * mj; bi.vz -= dz * mj;
                bj.vx += dx * mi; bj.vy += dy * mi; bj.vz += dz * mi;
            }
        }
        for (uint i = 0; i < n; i++)
        {
            Body@ b = bodies[i];
            b.x += dt * b.vx;
            b.y += dt * b.vy;
            b.z += dt * b.vz;
        }
    }

    double energy = 0.0;
    for (uint i = 0; i < n; i++)
    {
        Body@ b = bodies[i];
        energy += 0.5 * b.mass * (b.vx * b.vx + b.vy * b.vy + b.vz * b.vz);
    }
    return int(energy * 100000.0);
}
