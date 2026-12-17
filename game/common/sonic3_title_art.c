/* Decode the stock standing Knuckles, resting hands and red banner from the
 * owner's ROM. Addresses are generated from the pinned source disassembly.
 * The original title updates hand tiles separately (Obj_SKTitle_HandAnim);
 * the base pose alone contains numbered development placeholders. */
#include "sonic3_title_art.h"
#include "genesis_compression.h"
#include <string.h>
#define ARMY_SITES_DEFINES_ONLY
#include "sonic3_knuckles_army_sites.inc"

static unsigned be16(const uint8_t *p) { return (unsigned)p[0] << 8 | p[1]; }
static size_t kos(const uint8_t *src, size_t size, uint8_t *out, size_t cap, size_t *used)
{
    return genesis_decode_extent(RCC_KOSINSKI, src, size, out, cap, used);
}
static size_t kosm(const uint8_t *src, size_t size, uint8_t *out, size_t cap)
{
    if (size < 2) return 0;
    size_t total = be16(src), pos = 2, n = 0;
    if (!total || total > cap) return 0;
    while (n < total && pos < size) {
        size_t used = 0, want = total - n > 4096 ? 4096 : total - n;
        if (kos(src + pos, size - pos, out + n, want, &used) != want) return 0;
        n += want; pos += used; pos = 2 + ((pos - 2 + 15) & ~(size_t)15);
    }
    return n == total ? n : 0;
}
static unsigned pixel(const uint8_t *tiles, size_t size, unsigned attr, unsigned x, unsigned y)
{
    if (attr & 0x800) x = 7 - x;
    if (attr & 0x1000) y = 7 - y;
    size_t pos = (attr & 0x7FF) * 32u + y * 4 + x / 2;
    if (pos >= size) return 0;
    unsigned b = tiles[pos]; return x & 1 ? b & 15 : b >> 4;
}
int s3_title_art_decode(const uint8_t *rom, size_t size, S3TitleArt *out)
{
    /* Scratch only during startup; keep the 68K fiber's stack small. */
    static uint8_t pose[0x7000], hands[0x3000], word[0x2400];
    static uint16_t map[40 * 28];
    memset(out, 0, sizeof *out);
    if (size < ARMY_ART_TITLE_HANDS_END || size < ARMY_MAP_TITLE_POSE_END ||
        size < ARMY_PAL_TITLE_KNUCKLES + 32 || size < ARMY_MAP_SK_BANNER + 184) return 0;
    size_t used = 0;
    if (kosm(rom + ARMY_ART_TITLE_POSE, ARMY_ART_TITLE_POSE_END - ARMY_ART_TITLE_POSE,
             pose, sizeof pose) != sizeof pose ||
        kos(rom + ARMY_ART_TITLE_HANDS, ARMY_ART_TITLE_HANDS_END - ARMY_ART_TITLE_HANDS,
            hands, sizeof hands, &used) < 0x24A0 ||
        kosm(rom + ARMY_ART_TITLE_WORD, ARMY_ART_TITLE_WORD_END - ARMY_ART_TITLE_WORD,
             word, sizeof word) != 0x2240 ||
        !rom[ARMY_MAP_TITLE_POSE] ||
        !genesis_decode_enigma(rom + ARMY_MAP_TITLE_POSE, ARMY_MAP_TITLE_POSE_END - ARMY_MAP_TITLE_POSE,
                               map, 40 * 28, 0)) return 0;
    /* First frame of SKTitle_AnimKnuckle1/2, matching the stock DMA ranges. */
    memcpy(pose + 0x2D * 32, hands + 0x1080, 0x5E0);
    memcpy(pose + 0x5C * 32, hands + 0x2220, 0x280);
    unsigned m = ARMY_MAP_SK_BANNER + be16(rom + ARMY_MAP_SK_BANNER);
    if (m > size || size - m < 182 || be16(rom + m) != 30) return 0;
    for (unsigned i = 14; i < 30; ++i) {
        const uint8_t *p = rom + m + 2 + i * 6;
        unsigned w = ((p[1] >> 2) & 3) + 1, h = (p[1] & 3) + 1, a = be16(p + 2);
        int x = (int16_t)be16(p + 4) + 124, y = (int8_t)p[0];
        if (x < 0 || y < 0 || x + w * 8 > S3_TITLE_WORD_W || y + h * 8 > S3_TITLE_WORD_H ||
            (a & 0x7FF) + w * h > 0x2240 / 32 || ((a >> 13) & 3) != 1) return 0;
    }
    for (unsigned y = 0; y < S3_TITLE_POSE_H; y += 8)
        for (unsigned x = 0; x < S3_TITLE_POSE_W; x += 8) {
            unsigned a = map[y / 8 * 40 + 20 + x / 8], tile = a & 0x7FF;
            if (tile >= sizeof pose / 32) return 0;
            unsigned palette = (a >> 13) & 3, shared_white = 0;
            if (palette != 1) {
                /* Knuckles uses palette 1, but the map reuses palette 0's
                 * solid-white tile inside his gloves. White is color 11 in
                 * both palettes. Retain these shared tiles while excluding
                 * Sonic's adjacent art/placeholders from the portrait. */
                if (palette) continue;
                unsigned i = 0;
                while (i < 32 && pose[tile * 32 + i] == 0xBB) ++i;
                shared_white = i == 32;
            }
            for (unsigned dy = 0; dy < 8; ++dy)
                for (unsigned dx = 0; dx < 8; ++dx) {
                    unsigned color = pixel(pose, sizeof pose, a, dx, dy);
                    /* Two boundary tiles mix Sonic's blue with Knuckles'
                     * red hair. Both palettes share red entries 2/3; keep
                     * those pixels without importing the adjacent Sonic. */
                    if (!palette && !shared_white && color != 2 && color != 3) continue;
                    out->pose[(y + dy) * S3_TITLE_POSE_W + x + dx] = (uint8_t)color;
                }
        }
    for (unsigned i = 14; i < 30; ++i) {
        const uint8_t *p = rom + m + 2 + i * 6;
        unsigned w = ((p[1] >> 2) & 3) + 1, h = (p[1] & 3) + 1, a = be16(p + 2);
        int x = (int16_t)be16(p + 4) + 124, y = (int8_t)p[0];
        for (unsigned dy = 0; dy < h * 8; ++dy)
            for (unsigned dx = 0; dx < w * 8; ++dx) {
                unsigned ix = a & 0x800 ? w * 8 - 1 - dx : dx;
                unsigned iy = a & 0x1000 ? h * 8 - 1 - dy : dy;
                unsigned tile = (a & 0x7FF) + ix / 8 * h + iy / 8;
                unsigned color = pixel(word, sizeof word, tile, ix & 7, iy & 7);
                if (color) out->word[(y + dy) * S3_TITLE_WORD_W + x + dx] = (uint8_t)color;
            }
    }
    for (unsigned i = 0; i < 16; ++i) out->colors[i] = (uint16_t)be16(rom + ARMY_PAL_TITLE_KNUCKLES + i * 2);
    return 1;
}
