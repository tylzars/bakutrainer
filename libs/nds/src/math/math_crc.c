#include <nitro/math.h>

void MATHi_CRC16InitTableRev(u16 *table, u16 poly) {
    u32 j;
    u32 crc;
    u32 i;

    for (i = 0; i < 256; i++) {
        crc = i;
        for (j = 0; j < 8; j++) {
            if (crc & 1) {
                crc = (crc >> 1) ^ poly;
            } else {
                crc >>= 1;
            }
        }
        table[i] = crc;
    }
}

void MATHi_CRC16UpdateRev(const u16 *table, u16 *context, const void *input, u32 length) {
    const u8 *p = input;
    u32 crc = *context;
    u32 i;

    for (i = 0; i < length; i++) {
        crc = table[(crc ^ *p++) & 0xff] ^ (crc >> 8);
    }
    *context = crc;
}

u16 MATH_CalcCRC16(const u16 *table, const void *data, u32 dataLength) {
    u16 crc = 0;

    MATHi_CRC16UpdateRev(table, &crc, data, dataLength);
    return crc;
}
