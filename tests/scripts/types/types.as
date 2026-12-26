string g_out;

enum Level { Low = 1, Mid = 5, High = 9 }

int main()
{
    int8 i8 = -120;
    int16 i16 = -30000;
    int32 i32 = -123456;
    int64 i64 = -9876543210;
    uint8 u8 = 250;
    uint16 u16 = 65000;
    uint32 u32 = 3000000000;
    uint64 u64 = 12345678901234;
    bool flag = true;
    float f = 3.25f;
    double d = 6.75;

    g_out += itos(int(i8)) + "," + itos(int(i16)) + "," + itos(i32) + "\n";
    g_out += i64tos(i64) + "," + u64tos(u64) + "\n";
    g_out += itos(int(u8)) + "," + itos(int(u16)) + "," + utos(u32) + "\n";

    // Narrowing & widening roundtrips
    int big = 0x12345689;
    int8 nb = int8(big);
    uint8 nub = uint8(big);
    int16 nw = int16(big);
    uint16 nuw = uint16(big);
    g_out += itos(int(nb)) + "," + itos(int(nub)) + "," + itos(int(nw)) + "," + itos(int(nuw)) + "\n";

    auto inferred = i32 + int(Low) + int(High);
    g_out += (flag ? "true" : "false") + ":" + itos(inferred) + "\n";
    g_out += ftos(f + float(i8)) + "," + dtos(d + double(u16)) + "\n";
    return int(Mid);
}
