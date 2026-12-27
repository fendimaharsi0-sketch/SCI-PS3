/*
 * Minimal self-contained ZIP reader + RFC 1951 DEFLATE decompressor + CRC32.
 * Pure C, endianness-independent (big-endian PS3 & little-endian host safe),
 * zero external library dependencies (no libz needed in ps3dev).
 */
#include "sci_zip.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static uint32_t g_crc_table[256];
static int g_crc_ready = 0;

static void init_crc_table(void) {
    uint32_t i, j, c;
    if (g_crc_ready) return;
    for (i = 0; i < 256; i++) {
        c = i;
        for (j = 0; j < 8; j++) {
            if (c & 1) c = 0xEDB88320U ^ (c >> 1);
            else c >>= 1;
        }
        g_crc_table[i] = c;
    }
    g_crc_ready = 1;
}

uint32_t sci_crc32(const void *data, size_t len) {
    const uint8_t *p = (const uint8_t *)data;
    uint32_t c = 0xFFFFFFFFU;
    size_t i;
    init_crc_table();
    for (i = 0; i < len; i++) {
        c = g_crc_table[(c ^ p[i]) & 0xFF] ^ (c >> 8);
    }
    return c ^ 0xFFFFFFFFU;
}

static uint16_t rd_le16(const uint8_t *p) {
    return (uint16_t)((uint16_t)p[0] | ((uint16_t)p[1] << 8));
}

static uint32_t rd_le32(const uint8_t *p) {
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) |
           ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

/* ---- RFC 1951 DEFLATE decompressor (based on Mark Adler's puff algorithm) ---- */

#define MAXBITS 15
#define MAXLCODES 286
#define MAXDCODES 30
#define MAXCODES (MAXLCODES + MAXDCODES)
#define FIXLCODES 288

typedef struct {
    const uint8_t *in;
    size_t inlen;
    size_t incnt;
    int bitbuf;
    int bitcnt;
    uint8_t *out;
    size_t outlen;
    size_t outcnt;
} inf_state_t;

typedef struct {
    short count[MAXBITS + 1];
    short symbol[MAXLCODES];
} inf_huff_t;

static int inf_bits(inf_state_t *s, int need) {
    long val = s->bitbuf;
    while (s->bitcnt < need) {
        if (s->incnt >= s->inlen) return -1;
        val |= (long)(s->in[s->incnt++]) << s->bitcnt;
        s->bitcnt += 8;
    }
    s->bitbuf = (int)(val >> need);
    s->bitcnt -= need;
    return (int)(val & ((1L << need) - 1));
}

static int inf_construct(inf_huff_t *h, const short *length, int n) {
    int symbol, len, left;
    short offs[MAXBITS + 1];
    for (len = 0; len <= MAXBITS; len++) h->count[len] = 0;
    for (symbol = 0; symbol < n; symbol++) h->count[length[symbol]]++;
    if (h->count[0] == n) return 0;
    left = 1;
    for (len = 1; len <= MAXBITS; len++) {
        left <<= 1;
        left -= h->count[len];
        if (left < 0) return left;
    }
    offs[1] = 0;
    for (len = 1; len < MAXBITS; len++) offs[len + 1] = (short)(offs[len] + h->count[len]);
    for (symbol = 0; symbol < n; symbol++) {
        if (length[symbol] != 0) h->symbol[offs[length[symbol]]++] = (short)symbol;
    }
    return left;
}

static int inf_decode(inf_state_t *s, const inf_huff_t *h) {
    int len, code = 0, first = 0, count, index = 0;
    int bitbuf = s->bitbuf;
    int left = s->bitcnt;
    const short *next = h->count + 1;
    for (len = 1; ; len++) {
        if (left == 0) {
            if (s->incnt >= s->inlen) return -10;
            bitbuf |= s->in[s->incnt++] << left;
            left += 8;
        }
        code |= bitbuf & 1;
        bitbuf >>= 1;
        left--;
        count = *next++;
        if (code - count < first) {
            s->bitbuf = bitbuf;
            s->bitcnt = left;
            return h->symbol[index + (code - first)];
        }
        index += count;
        first += count;
        first <<= 1;
        code <<= 1;
        if (len >= MAXBITS) return -10;
    }
}

static int inf_codes(inf_state_t *s, const inf_huff_t *lencode, const inf_huff_t *distcode) {
    static const short lens[29] = {
        3, 4, 5, 6, 7, 8, 9, 10, 11, 13, 15, 17, 19, 23, 27, 31,
        35, 43, 51, 59, 67, 83, 99, 115, 131, 163, 195, 227, 258
    };
    static const short lext[29] = {
        0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 2, 2, 2, 2,
        3, 3, 3, 3, 4, 4, 4, 4, 5, 5, 5, 5, 0
    };
    static const short dists[30] = {
        1, 2, 3, 4, 5, 7, 9, 13, 17, 25, 33, 49, 65, 97, 129, 193,
        257, 385, 513, 769, 1025, 1537, 2049, 3073, 4097, 6145,
        8193, 12289, 16385, 24577
    };
    static const short dext[30] = {
        0, 0, 0, 0, 1, 1, 2, 2, 3, 3, 4, 4, 5, 5, 6, 6,
        7, 7, 8, 8, 9, 9, 10, 10, 11, 11, 12, 12, 13, 13
    };
    int symbol, len, extra;
    unsigned dist;

    for (;;) {
        symbol = inf_decode(s, lencode);
        if (symbol < 0) return symbol;
        if (symbol < 256) {
            if (s->outcnt >= s->outlen) return -1;
            s->out[s->outcnt++] = (uint8_t)symbol;
        } else if (symbol > 256) {
            symbol -= 257;
            if (symbol >= 29) return -10;
            extra = inf_bits(s, lext[symbol]);
            if (extra < 0) return -10;
            len = lens[symbol] + extra;
            symbol = inf_decode(s, distcode);
            if (symbol < 0 || symbol >= 30) return -10;
            extra = inf_bits(s, dext[symbol]);
            if (extra < 0) return -10;
            dist = (unsigned)(dists[symbol] + extra);
            if (dist > s->outcnt) return -11;
            if (s->outcnt + (size_t)len > s->outlen) return -1;
            while (len--) {
                s->out[s->outcnt] = s->out[s->outcnt - dist];
                s->outcnt++;
            }
        } else {
            return 0; /* end of block */
        }
    }
}

static int inf_stored(inf_state_t *s) {
    unsigned len;
    s->bitbuf = 0;
    s->bitcnt = 0;
    if (s->incnt + 4 > s->inlen) return -2;
    len = (unsigned)s->in[s->incnt] | ((unsigned)s->in[s->incnt + 1] << 8);
    if (s->in[s->incnt] != (uint8_t)(~s->in[s->incnt + 2]) ||
        s->in[s->incnt + 1] != (uint8_t)(~s->in[s->incnt + 3]))
        return -2;
    s->incnt += 4;
    if (s->incnt + len > s->inlen) return -2;
    if (s->outcnt + len > s->outlen) return -1;
    memcpy(s->out + s->outcnt, s->in + s->incnt, len);
    s->incnt += len;
    s->outcnt += len;
    return 0;
}

static int inf_fixed(inf_state_t *s) {
    static int virgin = 1;
    static inf_huff_t lencode, distcode;
    if (virgin) {
        short lengths[FIXLCODES];
        int sym;
        for (sym = 0; sym < 144; sym++) lengths[sym] = 8;
        for (; sym < 256; sym++) lengths[sym] = 9;
        for (; sym < 280; sym++) lengths[sym] = 7;
        for (; sym < FIXLCODES; sym++) lengths[sym] = 8;
        inf_construct(&lencode, lengths, FIXLCODES);
        for (sym = 0; sym < MAXDCODES; sym++) lengths[sym] = 5;
        inf_construct(&distcode, lengths, MAXDCODES);
        virgin = 0;
    }
    return inf_codes(s, &lencode, &distcode);
}

static int inf_dynamic(inf_state_t *s) {
    static const short order[19] = {
        16, 17, 18, 0, 8, 7, 9, 6, 10, 5, 11, 4, 12, 3, 13, 2, 14, 1, 15
    };
    int nlen, ndist, ncode, index, err;
    short lengths[MAXCODES];
    inf_huff_t lencode, distcode;

    nlen = inf_bits(s, 5);
    ndist = inf_bits(s, 5);
    ncode = inf_bits(s, 4);
    if (nlen < 0 || ndist < 0 || ncode < 0) return -10;
    nlen += 257;
    ndist += 1;
    ncode += 4;
    if (nlen > MAXLCODES || ndist > MAXDCODES) return -3;

    for (index = 0; index < ncode; index++) {
        int b = inf_bits(s, 3);
        if (b < 0) return -10;
        lengths[order[index]] = (short)b;
    }
    for (; index < 19; index++) lengths[order[index]] = 0;

    err = inf_construct(&lencode, lengths, 19);
    if (err != 0) return -4;

    index = 0;
    while (index < nlen + ndist) {
        int symbol = inf_decode(s, &lencode);
        int len = 0;
        if (symbol < 0) return symbol;
        if (symbol < 16) {
            lengths[index++] = (short)symbol;
        } else {
            int extra;
            if (symbol == 16) {
                if (index == 0) return -5;
                len = lengths[index - 1];
                extra = inf_bits(s, 2);
                if (extra < 0) return -10;
                symbol = 3 + extra;
            } else if (symbol == 17) {
                extra = inf_bits(s, 3);
                if (extra < 0) return -10;
                symbol = 3 + extra;
            } else {
                extra = inf_bits(s, 7);
                if (extra < 0) return -10;
                symbol = 11 + extra;
            }
            if (index + symbol > nlen + ndist) return -6;
            while (symbol--) lengths[index++] = (short)len;
        }
    }
    if (lengths[256] == 0) return -9;
    err = inf_construct(&lencode, lengths, nlen);
    if (err && (err < 0 || nlen != lencode.count[0] + lencode.count[1])) return -7;
    err = inf_construct(&distcode, lengths + nlen, ndist);
    if (err && (err < 0 || ndist != distcode.count[0] + distcode.count[1])) return -8;
    return inf_codes(s, &lencode, &distcode);
}

static int deflate_inflate(uint8_t *dst, size_t dst_len, const uint8_t *src, size_t src_len) {
    inf_state_t s;
    int last, type, err = 0;
    s.in = src;
    s.inlen = src_len;
    s.incnt = 0;
    s.bitbuf = 0;
    s.bitcnt = 0;
    s.out = dst;
    s.outlen = dst_len;
    s.outcnt = 0;
    do {
        last = inf_bits(&s, 1);
        type = inf_bits(&s, 2);
        if (last < 0 || type < 0) return -10;
        if (type == 0) err = inf_stored(&s);
        else if (type == 1) err = inf_fixed(&s);
        else if (type == 2) err = inf_dynamic(&s);
        else err = -1;
        if (err != 0) return err;
    } while (!last);
    return (int)s.outcnt;
}

/* ---- ZIP archive reader ---- */

int sci_zip_open(sci_zip_t *z, const char *path) {
    FILE *fp;
    long sz;
    size_t i, eocd = 0;
    int found = 0, total, cd_idx;
    uint32_t cd_off, cd_size, pos;

    memset(z, 0, sizeof(*z));
    fp = fopen(path, "rb");
    if (!fp) return -1;
    fseek(fp, 0, SEEK_END);
    sz = ftell(fp);
    fseek(fp, 0, SEEK_SET);
    if (sz < 22 || sz > 64 * 1024 * 1024) {
        fclose(fp);
        return -2;
    }
    z->file_data = (uint8_t *)malloc((size_t)sz);
    if (!z->file_data) {
        fclose(fp);
        return -3;
    }
    if (fread(z->file_data, 1, (size_t)sz, fp) != (size_t)sz) {
        free(z->file_data);
        z->file_data = NULL;
        fclose(fp);
        return -4;
    }
    fclose(fp);
    z->file_size = (size_t)sz;

    /* Locate End of Central Directory signature 0x06054b50 */
    {
        size_t min_pos = (z->file_size > 65557) ? (z->file_size - 65557) : 0;
        for (i = z->file_size - 22; ; i--) {
            if (rd_le32(z->file_data + i) == 0x06054b50U) {
                eocd = i;
                found = 1;
                break;
            }
            if (i == min_pos) break;
        }
    }
    if (!found) {
        sci_zip_close(z);
        return -5;
    }

    total = (int)rd_le16(z->file_data + eocd + 10);
    cd_size = rd_le32(z->file_data + eocd + 12);
    cd_off = rd_le32(z->file_data + eocd + 16);
    if (total <= 0 || cd_off + cd_size > z->file_size) {
        sci_zip_close(z);
        return -6;
    }

    z->entries = (sci_zip_entry_t *)calloc((size_t)total, sizeof(sci_zip_entry_t));
    if (!z->entries) {
        sci_zip_close(z);
        return -7;
    }

    pos = cd_off;
    for (cd_idx = 0; cd_idx < total && pos + 46 <= z->file_size; cd_idx++) {
        uint16_t namelen, extralen, commlen;
        sci_zip_entry_t *e = &z->entries[cd_idx];
        if (rd_le32(z->file_data + pos) != 0x02014b50U) break;
        e->method = rd_le16(z->file_data + pos + 10);
        e->crc32 = rd_le32(z->file_data + pos + 16);
        e->comp_size = rd_le32(z->file_data + pos + 20);
        e->uncomp_size = rd_le32(z->file_data + pos + 24);
        namelen = rd_le16(z->file_data + pos + 28);
        extralen = rd_le16(z->file_data + pos + 30);
        commlen = rd_le16(z->file_data + pos + 32);
        e->local_offset = rd_le32(z->file_data + pos + 42);
        if (pos + 46 + namelen <= z->file_size) {
            size_t cpy = (namelen < sizeof(e->name) - 1) ? namelen : (sizeof(e->name) - 1);
            memcpy(e->name, z->file_data + pos + 46, cpy);
            e->name[cpy] = '\0';
        }
        pos += 46 + namelen + extralen + commlen;
        z->count++;
    }
    return 0;
}

void sci_zip_close(sci_zip_t *z) {
    if (z->file_data) free(z->file_data);
    if (z->entries) free(z->entries);
    memset(z, 0, sizeof(*z));
}

int sci_zip_find_by_crc(const sci_zip_t *z, uint32_t crc, uint32_t expected_size) {
    int i;
    for (i = 0; i < z->count; i++) {
        if (z->entries[i].crc32 == crc &&
            (expected_size == 0 || z->entries[i].uncomp_size == expected_size)) {
            return i;
        }
    }
    return -1;
}

int sci_zip_find_by_name(const sci_zip_t *z, const char *name) {
    int i;
    for (i = 0; i < z->count; i++) {
        if (strcmp(z->entries[i].name, name) == 0) return i;
    }
    return -1;
}

int sci_zip_extract(const sci_zip_t *z, int index, uint8_t *dst, size_t dst_size) {
    const sci_zip_entry_t *e;
    uint32_t off;
    uint16_t namelen, extralen;
    const uint8_t *comp;
    uint32_t got_crc;

    if (index < 0 || index >= z->count) return -1;
    e = &z->entries[index];
    if (e->uncomp_size > dst_size) return -2;
    off = e->local_offset;
    if (off + 30 > z->file_size) return -3;
    if (rd_le32(z->file_data + off) != 0x04034b50U) return -4;
    namelen = rd_le16(z->file_data + off + 26);
    extralen = rd_le16(z->file_data + off + 28);
    off += 30 + namelen + extralen;
    if (off + e->comp_size > z->file_size) return -5;
    comp = z->file_data + off;

    if (e->method == 0) {
        if (e->comp_size != e->uncomp_size) return -6;
        memcpy(dst, comp, e->uncomp_size);
    } else if (e->method == 8) {
        int res = deflate_inflate(dst, e->uncomp_size, comp, e->comp_size);
        if (res != (int)e->uncomp_size) return -100 + (res < 0 ? res : -99);
    } else {
        return -7; /* unsupported compression method */
    }

    got_crc = sci_crc32(dst, e->uncomp_size);
    if (got_crc != e->crc32) return -8;
    return 0;
}
