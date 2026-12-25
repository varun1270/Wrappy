#include "qr_code.h"

#include <assert.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#include "util/log.h"

// QR codes of versions 1 to 5, storing bytes with the level L of correction:
// all of them have a single block of data, and at most one alignment pattern.

#define MAX_VERSION 5
#define MAX_SIZE (17 + 4 * MAX_VERSION)
#define MAX_CODEWORDS 134
#define MARGIN 4

static const struct {
    int data; // number of codewords
    int correction;
} VERSIONS[MAX_VERSION] = {{19, 7}, {34, 10}, {55, 15}, {80, 20}, {108, 26}};

struct qr {
    int size;
    uint8_t dark[MAX_SIZE][MAX_SIZE]; // [y][x]
    uint8_t fixed[MAX_SIZE][MAX_SIZE]; // not a module of data
};

// multiplication in GF(2^8)
static uint8_t
multiply(uint8_t a, uint8_t b) {
    unsigned r = 0;
    for (int i = 7; i >= 0; --i) {
        r = (r << 1) ^ ((r >> 7) * 0x11D);
        r ^= ((b >> i) & 1) * a;
    }
    return r;
}

static void
add_correction(uint8_t *codewords, int data, int correction) {
    // the coefficients of the generator polynomial
    uint8_t divisor[30] = {0};
    assert(correction <= (int) sizeof(divisor));
    divisor[correction - 1] = 1;
    uint8_t root = 1;
    for (int i = 0; i < correction; ++i) {
        for (int j = 0; j < correction; ++j) {
            divisor[j] = multiply(divisor[j], root);
            if (j + 1 < correction) {
                divisor[j] ^= divisor[j + 1];
            }
        }
        root = multiply(root, 2);
    }

    uint8_t *rest = codewords + data;
    memset(rest, 0, correction);
    for (int i = 0; i < data; ++i) {
        uint8_t factor = codewords[i] ^ rest[0];
        memmove(rest, rest + 1, correction - 1);
        rest[correction - 1] = 0;
        for (int j = 0; j < correction; ++j) {
            rest[j] ^= multiply(divisor[j], factor);
        }
    }
}

static void
set_fixed(struct qr *qr, int x, int y, bool dark) {
    if (x >= 0 && y >= 0 && x < qr->size && y < qr->size) {
        qr->dark[y][x] = dark;
        qr->fixed[y][x] = 1;
    }
}

static void
draw_format(struct qr *qr, int mask) {
    unsigned data = 1 << 3 | mask; // 1 is the level L
    unsigned rest = data;
    for (int i = 0; i < 10; ++i) {
        rest = (rest << 1) ^ ((rest >> 9) * 0x537);
    }
    unsigned bits = (data << 10 | rest) ^ 0x5412;
    int size = qr->size;
    for (int i = 0; i < 15; ++i) {
        bool dark = bits >> i & 1;
        // around the top left corner, skipping the timing patterns
        if (i < 8) {
            set_fixed(qr, 8, i < 6 ? i : i + 1, dark);
        } else {
            set_fixed(qr, i == 8 ? 7 : 14 - i, 8, dark);
        }
        // the copy, along the two other corners
        if (i < 8) {
            set_fixed(qr, size - 1 - i, 8, dark);
        } else {
            set_fixed(qr, 8, size - 15 + i, dark);
        }
    }
    set_fixed(qr, 8, size - 8, true);
}

static void
draw_patterns(struct qr *qr, int version) {
    int size = qr->size;
    for (int i = 0; i < size; ++i) {
        set_fixed(qr, 6, i, i % 2 == 0);
        set_fixed(qr, i, 6, i % 2 == 0);
    }
    const int corners[3][2] = {{3, 3}, {size - 4, 3}, {3, size - 4}};
    for (int i = 0; i < 3; ++i) {
        for (int dy = -4; dy <= 4; ++dy) {
            for (int dx = -4; dx <= 4; ++dx) {
                int d = MAX(abs(dx), abs(dy));
                set_fixed(qr, corners[i][0] + dx, corners[i][1] + dy,
                          d != 2 && d != 4);
            }
        }
    }
    if (version > 1) {
        for (int dy = -2; dy <= 2; ++dy) {
            for (int dx = -2; dx <= 2; ++dx) {
                set_fixed(qr, size - 7 + dx, size - 7 + dy,
                          MAX(abs(dx), abs(dy)) != 1);
            }
        }
    }
    draw_format(qr, 0); // reserve the room
}

static void
draw_codewords(struct qr *qr, const uint8_t *codewords, int count) {
    int bit = 0;
    for (int right = qr->size - 1; right >= 1; right -= 2) {
        if (right == 6) {
            right = 5; // the timing pattern
        }
        bool upward = !((right + 1) & 2);
        for (int i = 0; i < qr->size; ++i) {
            int y = upward ? qr->size - 1 - i : i;
            for (int x = right; x > right - 2; --x) {
                if (!qr->fixed[y][x] && bit < 8 * count) {
                    qr->dark[y][x] = codewords[bit / 8] >> (7 - bit % 8) & 1;
                    ++bit;
                }
            }
        }
    }
    assert(bit == 8 * count);
}

static void
apply_mask(struct qr *qr, int mask) {
    for (int y = 0; y < qr->size; ++y) {
        for (int x = 0; x < qr->size; ++x) {
            bool invert;
            switch (mask) {
                case 0: invert = !((x + y) % 2); break;
                case 1: invert = !(y % 2); break;
                case 2: invert = !(x % 3); break;
                case 3: invert = !((x + y) % 3); break;
                case 4: invert = !((x / 3 + y / 2) % 2); break;
                case 5: invert = !(x * y % 2 + x * y % 3); break;
                case 6: invert = !((x * y % 2 + x * y % 3) % 2); break;
                default: invert = !(((x + y) % 2 + x * y % 3) % 2); break;
            }
            qr->dark[y][x] ^= invert && !qr->fixed[y][x];
        }
    }
}

static bool
get_module(const struct qr *qr, int line, int i, bool vertical) {
    return vertical ? qr->dark[i][line] : qr->dark[line][i];
}

// how difficult to read it is
static int
get_penalty(const struct qr *qr) {
    int size = qr->size;
    int penalty = 0;
    int dark = 0;
    for (int vertical = 0; vertical < 2; ++vertical) {
        for (int line = 0; line < size; ++line) {
            int run = 0;
            unsigned last = 0;
            for (int i = 0; i < size; ++i) {
                bool module = get_module(qr, line, i, vertical);
                bool same = i && module == get_module(qr, line, i - 1,
                                                      vertical);
                run = same ? run + 1 : 1;
                penalty += run == 5 ? 3 : run > 5 ? 1 : 0;
                // looks like a corner
                last = (last << 1 | module) & 0x7FF;
                if (i >= 10 && (last == 0x5D0 || last == 0x05D)) {
                    penalty += 40;
                }
            }
        }
    }
    for (int y = 0; y < size; ++y) {
        for (int x = 0; x < size; ++x) {
            bool d = qr->dark[y][x];
            dark += d;
            if (x && y && d == qr->dark[y - 1][x] && d == qr->dark[y][x - 1]
                    && d == qr->dark[y - 1][x - 1]) {
                penalty += 3;
            }
        }
    }
    return penalty + abs(dark * 20 - size * size * 10) / (size * size) * 10;
}

SDL_Surface *
sc_qr_code_create(const char *text) {
    int len = strlen(text);
    int version = 1;
    // the mode and the length take 12 bits
    while (version <= MAX_VERSION && len + 2 > VERSIONS[version - 1].data) {
        ++version;
    }
    if (version > MAX_VERSION) {
        LOGW("Text too long for a QR code");
        return NULL;
    }
    int data = VERSIONS[version - 1].data;
    int correction = VERSIONS[version - 1].correction;

    uint8_t codewords[MAX_CODEWORDS];
    codewords[0] = 0x40 | len >> 4;
    codewords[1] = (len & 0xF) << 4;
    for (int i = 0; i < len; ++i) {
        uint8_t c = text[i];
        codewords[i + 1] |= c >> 4;
        codewords[i + 2] = (c & 0xF) << 4;
    }
    for (int i = len + 2; i < data; ++i) {
        codewords[i] = (i - len) % 2 ? 0x11 : 0xEC;
    }
    add_correction(codewords, data, correction);

    struct qr base;
    memset(&base, 0, sizeof(base));
    base.size = 17 + 4 * version;
    draw_patterns(&base, version);
    draw_codewords(&base, codewords, data + correction);

    struct qr best = base;
    int best_penalty = -1;
    for (int mask = 0; mask < 8; ++mask) {
        struct qr qr = base;
        apply_mask(&qr, mask);
        draw_format(&qr, mask);
        int penalty = get_penalty(&qr);
        if (best_penalty < 0 || penalty < best_penalty) {
            best_penalty = penalty;
            best = qr;
        }
    }

    int side = best.size + 2 * MARGIN;
    SDL_Surface *image = SDL_CreateSurface(side, side, SDL_PIXELFORMAT_RGBA32);
    if (!image) {
        LOGW("Could not create an image: %s", SDL_GetError());
        return NULL;
    }
    for (int y = 0; y < side; ++y) {
        uint8_t *row = (uint8_t *) image->pixels + y * image->pitch;
        for (int x = 0; x < side; ++x) {
            int mx = x - MARGIN;
            int my = y - MARGIN;
            bool inside = mx >= 0 && my >= 0 && mx < best.size
                       && my < best.size;
            uint8_t value = inside && best.dark[my][mx] ? 0 : 255;
            memset(&row[4 * x], value, 3);
            row[4 * x + 3] = 255;
        }
    }
    return image;
}
