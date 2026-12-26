string g_out;

void throwWithBox()
{
    TrackedBox guarded(99, 3);
    RaiseError();
}

int main()
{
    // 8B POD Vec2i
    Vec2i v1(3, 4);
    Vec2i v2(5, -2);
    Vec2i v3 = vec2i_add(v1, v2);
    int d2 = vec2i_dot(v3, v1);
    g_out += itos(v3.x) + "," + itos(v3.y) + "," + itos(d2) + "\n";

    // 16B POD Vec4f
    Vec4f f1(1.0f, 2.0f, 3.0f, 4.0f);
    Vec4f f2(0.5f, 1.5f, 2.5f, 3.5f);
    Vec4f f3 = vec4f_add(f1, f2);
    float d4 = vec4f_dot(f3, f1);
    g_out += ftos(f3.x) + "," + ftos(f3.w) + "," + ftos(d4) + "\n";

    // 32B POD Mat2d
    Mat2d m1(2.0, 1.0, 3.0, 4.0);
    Mat2d m2(1.0, 2.0, 0.5, 1.5);
    Mat2d m3 = mat2d_mul(m1, m2);
    double det = mat2d_det(m3);
    g_out += dtos(m3.m00) + "," + dtos(m3.m11) + "," + dtos(det) + "\n";

    // Non-POD TrackedBox (value lifetime across copies and exceptions)
    int boxSum = 0;
    {
        TrackedBox a = make_box(10, 1);
        TrackedBox b(20, 2);
        TrackedBox c = a;
        boxSum = sum_boxes(c, b);
    }
    g_out += "after-block:" + itos(live_boxes()) + "\n";
    try
    {
        throwWithBox();
    }
    catch
    {
        g_out += "box-caught:" + itos(live_boxes()) + "\n";
    }
    g_out += itos(boxSum) + "," + itos(live_boxes()) + "\n";
    return d2 + boxSum;
}
