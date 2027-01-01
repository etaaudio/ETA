/* Checks common/eta_proto against docs/SPEC.md Appendix A.
 * SPDX-License-Identifier: MIT
 * Build and run:  cc -std=c11 -Wall -Wextra -Werror -I common common/eta_proto.c tests/test_proto.c -o /tmp/test_proto && /tmp/test_proto */
#include "eta_proto.h"
#include "eta_update.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

/* Hex text as printed in SPEC.md (offsets stripped) -> bytes. */
static size_t unhex(const char *s, uint8_t *out)
{
    size_t n = 0;
    unsigned v;
    int k;
    while (sscanf(s, " %2x%n", &v, &k) == 1) { out[n++] = (uint8_t)v; s += k; }
    return n;
}

static void same(const char *name, const uint8_t *got, size_t glen, const char *hex)
{
    uint8_t want[128];
    size_t wlen = unhex(hex, want);
    if (glen != wlen || memcmp(got, want, wlen)) {
        printf("FAIL %s: built %zu bytes, spec has %zu\n", name, glen, wlen);
        for (size_t i = 0; i < glen; i++) printf("%02x%s", got[i], i % 16 == 15 ? "\n" : " ");
        printf("\n");
        assert(0);
    }
    /* Every spec example must pass the receive-side check at its real length. */
    int r = eta_validate(want, wlen, got[3] == ETA_T_AUDIO ? 0 : 8);
    assert(r == (got[3] == ETA_T_AUDIO ? ETA_AUDIO_HDR : (int)wlen));
    printf("ok   %s (%zu bytes)\n", name, wlen);
}

#define CAP 2048
static uint8_t b[CAP];
#define TLV(tag, ptr, len) assert(eta_ctrl_add_tlv(b, CAP, tag, ptr, len) == 0)
static void u8t(uint8_t tag, uint8_t v)   { TLV(tag, &v, 1); }
static void u16t(uint8_t tag, uint16_t v) { uint8_t t[2]; eta_put16(t, v); TLV(tag, t, 2); }
static void u32t(uint8_t tag, uint32_t v) { uint8_t t[4]; eta_put32(t, v); TLV(tag, t, 4); }
static void u64t(uint8_t tag, uint64_t v) { uint8_t t[8]; eta_put64(t, v); TLV(tag, t, 8); }
static void strt(uint8_t tag, const char *s) { TLV(tag, s, (uint8_t)strlen(s)); }
static void sum4(uint8_t tag, uint16_t a, uint16_t c, uint16_t d, uint16_t e)
{
    uint8_t t[8]; eta_put16(t, a); eta_put16(t + 2, c); eta_put16(t + 4, d); eta_put16(t + 6, e);
    TLV(tag, t, 8);
}

enum { SND = 0x3A1F, RCV = 0xC407, GEN = 0x51E2 };

static void spec_examples(void)
{
    static const uint8_t v1 = 1;

    eta_ctrl_begin(b, CAP, ETA_T_HELLO, SND);
    TLV(ETA_TAG_VERSIONS, &v1, 1); strt(ETA_TAG_NAME, "Studio Mac");
    same("A.1 HELLO", b, eta_ctrl_finish(b),
         "57 46 01 10 1f 3a 0f 00 01 01 01 02 0a 53 74 75 64 69 6f 20 4d 61 63");

    eta_ctrl_begin(b, CAP, ETA_T_CAPS, RCV);
    TLV(ETA_TAG_VERSIONS, &v1, 1); strt(ETA_TAG_NAME, "eta-rx"); strt(ETA_TAG_DAC_NAME, "USB DAC");
    {
        const struct { uint8_t f; uint32_t r; } fl[] = {
            { ETA_FMT_S32_LE, 44100 }, { ETA_FMT_S32_LE, 48000 }, { ETA_FMT_S32_LE, 96000 },
            { ETA_FMT_S32_LE, 192000 }, { ETA_FMT_DSD_U32_BE, 352800 } };
        uint8_t t[25];
        for (int i = 0; i < 5; i++) { t[i * 5] = fl[i].f; eta_put32(t + i * 5 + 1, fl[i].r); }
        TLV(ETA_TAG_FORMATS, t, sizeof t);
    }
    u16t(ETA_TAG_MAX_PACKET, 8960); u8t(ETA_TAG_STATE, ETA_ST_IDLE);
    same("A.2 CAPS", b, eta_ctrl_finish(b),
         "57 46 01 11 07 c4 36 00 01 01 01 02 06 65 74 61 2d 72 78 03 07 55 53 42 20 44 41 43 04 19 04 44"
         "ac 00 00 04 80 bb 00 00 04 00 77 01 00 04 00 ee 02 00 10 20 62 05 00 05 02 00 23 06 01 01");

    eta_ctrl_begin(b, CAP, ETA_T_PROBE, SND);
    u16t(ETA_TAG_PROBE_SIZE, 64);
    TLV(ETA_TAG_PAD, NULL, (uint8_t)(64 - eta_ctrl_finish(b) - 2));
    same("A.3 PROBE", b, eta_ctrl_finish(b),
         "57 46 01 15 1f 3a 38 00 17 02 40 00 18 32"
         "00 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00"
         "00 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00");

    eta_ctrl_begin(b, CAP, ETA_T_PROBE_OK, RCV);
    u16t(ETA_TAG_PROBE_SIZE, 64);
    same("A.4 PROBE_OK", b, eta_ctrl_finish(b), "57 46 01 16 07 c4 04 00 17 02 40 00");

    eta_ctrl_begin(b, CAP, ETA_T_OPEN, SND);
    u16t(ETA_TAG_GENERATION, GEN); u8t(ETA_TAG_FORMAT, ETA_FMT_S32_LE); u32t(ETA_TAG_RATE, 44100);
    u16t(ETA_TAG_MAX_PACKET, 1500); u8t(ETA_TAG_PACKETS_PER_CYCLE, 1); u16t(ETA_TAG_CYCLE_US, ETA_CYCLE_US);
    same("A.5 OPEN", b, eta_ctrl_finish(b),
         "57 46 01 12 1f 3a 18 00 07 02 e2 51 08 01 04 09 04 44 ac 00 00 05 02 dc 05 0a 01 01 0b 02 f4 01");

    eta_ctrl_begin(b, CAP, ETA_T_OPEN_OK, RCV);
    u16t(ETA_TAG_GENERATION, GEN); u32t(ETA_TAG_ALSA_BUFFER, 1764); u32t(ETA_TAG_ALSA_PERIOD, 220);
    same("A.6 OPEN_OK", b, eta_ctrl_finish(b),
         "57 46 01 13 07 c4 10 00 07 02 e2 51 0c 04 e4 06 00 00 0d 04 dc 00 00 00");

    eta_ctrl_begin(b, CAP, ETA_T_STATUS, RCV);
    u8t(ETA_TAG_STATE, ETA_ST_STREAMING); u16t(ETA_TAG_GENERATION, GEN); u8t(ETA_TAG_OUTPUT_RUNNING, 1);
    u64t(ETA_TAG_PLAYED_POS, 441000); u32t(ETA_TAG_OUTPUT_DELAY, 882); u32t(ETA_TAG_RING_LEVEL, 1323);
    TLV(ETA_TAG_COUNTERS, NULL, 24);
    sum4(ETA_TAG_ARRIVAL_SUMMARY, 500, 512, 531, 547);
    sum4(ETA_TAG_WRITE_SUMMARY, 500, 503, 509, 522);
    same("A.7 STATUS", b, eta_ctrl_finish(b),
         "57 46 01 20 07 c4 4e 00 06 01 02 07 02 e2 51 16 01 01 10 08 a8 ba 06 00 00 00 00 00 11 04 72 03"
         "00 00 12 04 2b 05 00 00 13 18 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00"
         "00 00 14 08 f4 01 00 02 13 02 23 02 15 08 f4 01 f7 01 fd 01 0a 02");

    eta_ctrl_begin(b, CAP, ETA_T_CLOSE, SND);
    u16t(ETA_TAG_GENERATION, GEN);
    same("A.8 CLOSE", b, eta_ctrl_finish(b), "57 46 01 14 1f 3a 04 00 07 02 e2 51");

    eta_ctrl_begin(b, CAP, ETA_T_ERROR, RCV);
    u16t(ETA_TAG_ERROR_CODE, ETA_ERR_UNSUPPORTED_FORMAT); TLV(ETA_TAG_VERSIONS, &v1, 1);
    strt(ETA_TAG_ERROR_TEXT, "format not in CAPS");
    same("A.9 ERROR", b, eta_ctrl_finish(b),
         "57 46 01 7f 07 c4 1b 00 20 02 02 00 01 01 01 21 12 66 6f 72 6d 61 74 20 6e 6f 74 20 69 6e 20 43 41 50 53");

    /* A.10: 23 frames claimed, first 2 shown. Redbook padded into S32_LE by <<16. */
    eta_audio_hdr h = { GEN, 23, 0, ETA_F_CYCLE_START, 0 };
    int n = eta_audio_hdr_write(b, &h);
    const int16_t pcm[4] = { 0, 0, 1000, -1000 };
    for (int i = 0; i < 4; i++) eta_put32(b + n + 4 * i, (uint32_t)(int32_t)pcm[i] << 16);
    same("A.10 AUDIO", b, n + 16,
         "57 46 01 01 e2 51 17 00 00 00 00 00 01 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00"
         "00 00 e8 03 00 00 18 fc");

    /* revision 1.9: a follower is told to hold a 1.5 ms lag */
    eta_ctrl_begin(b, CAP, ETA_T_SYNC, SND);
    u16t(ETA_TAG_GENERATION, GEN); u32t(ETA_TAG_TARGET_LAG, 1500000);
    same("A.16 SYNC", b, eta_ctrl_finish(b), "57 46 01 18 1f 3a 0a 00 07 02 e2 51 24 04 60 e3 16 00");

    /* revision 1.10: two DACs, the first leading */
    eta_ctrl_begin(b, CAP, ETA_T_SET, SND);
    strt(ETA_TAG_OUTPUT_ID, "hw:CARD=Max,DEV=0"); strt(ETA_TAG_OUTPUT_ID, "hw:CARD=E2,DEV=0");
    same("A.17 SET", b, eta_ctrl_finish(b),
         "57 46 01 17 1f 3a 25 00 1c 11 68 77 3a 43 41 52 44 3d 4d 61 78 2c 44 45 56 3d 30 1c 10 68 77 3a"
         "43 41 52 44 3d 45 32 2c 44 45 56 3d 30");

    eta_audio_hdr z = { GEN, 0, 1201, 0, 26484 };
    same("A.11 AUDIO zero-frame", b, eta_audio_hdr_write(b, &z),
         "57 46 01 01 e2 51 00 00 b1 04 00 00 00 00 00 00 74 67 00 00 00 00 00 00");
}

static void round_trips(void)
{
    /* Audio header. */
    eta_audio_hdr in = { 0xFFFF, 1234, 0xFFFFFFFFu, ETA_F_CYCLE_START, 0x0123456789ABCDEFull }, out;
    eta_audio_hdr_write(b, &in);
    assert(eta_audio_hdr_read(b, ETA_AUDIO_HDR, &out) == 0);
    /* Field by field: the struct has padding before pos, which memcmp would compare too. */
    assert(in.generation == out.generation && in.frames == out.frames && in.seq == out.seq &&
           in.flags == out.flags && in.pos == out.pos);

    /* STATUS read back through the iterator. */
    uint8_t pkt[128];
    size_t len = unhex("57 46 01 20 07 c4 4e 00 06 01 02 07 02 e2 51 16 01 01 10 08 a8 ba 06 00 00 00 00 00 11 04 72 03"
                       "00 00 12 04 2b 05 00 00 13 18 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00"
                       "00 00 14 08 f4 01 00 02 13 02 23 02 15 08 f4 01 f7 01 fd 01 0a 02", pkt);
    eta_ctrl_hdr ch;
    assert(eta_ctrl_hdr_read(pkt, len, &ch) == 0 && ch.type == ETA_T_STATUS && ch.epoch == RCV);
    size_t off = ETA_CTRL_HDR;
    uint8_t tag, vl;
    const uint8_t *v;
    int seen = 0;
    while (eta_ctrl_next_tlv(pkt, len, &off, &tag, &v, &vl) == 1) {
        seen++;
        if (tag == ETA_TAG_PLAYED_POS) assert(vl == 8 && eta_get64(v) == 441000);
        if (tag == ETA_TAG_RING_LEVEL) assert(eta_get32(v) == 1323);
    }
    assert(seen == 9);

    /* Long lists span repeated TLVs (SPEC 6.2): 60 formats = 300 bytes. */
    eta_ctrl_begin(b, CAP, ETA_T_CAPS, RCV);
    uint8_t f[300] = { 0 };
    TLV(ETA_TAG_FORMATS, f, 250); TLV(ETA_TAG_FORMATS, f + 250, 50);
    assert(eta_validate(b, eta_ctrl_finish(b), 0) == 8 + 252 + 52);

    /* Encoding refuses to overrun the caller's buffer. */
    uint8_t small[12];
    eta_ctrl_begin(small, sizeof small, ETA_T_CLOSE, SND);
    assert(eta_ctrl_add_tlv(small, sizeof small, ETA_TAG_GENERATION, "\1\2", 2) == 0);
    assert(eta_ctrl_add_tlv(small, sizeof small, ETA_TAG_GENERATION, "\1\2", 2) == -ETA_ESPACE);
    printf("ok   round trips\n");
}

static void validation_rules(void)
{
    uint8_t p[64] = { 0 };

    /* SPEC 2.3 / A.15: a 23-byte HELLO arrives padded to 46; real length wins. */
    size_t n = unhex("57 46 01 10 1f 3a 0f 00 01 01 01 02 0a 53 74 75 64 69 6f 20 4d 61 63", p);
    assert(n == 23 && eta_validate(p, 46, 0) == 23);
    /* ...and truncated is short. */
    assert(eta_validate(p, 22, 0) == -ETA_ESHORT);

    /* SPEC 3: magic, version, type. */
    p[0] = 'X'; assert(eta_validate(p, 46, 0) == -ETA_EMAGIC); p[0] = ETA_MAGIC0;
    p[2] = 2;   assert(eta_validate(p, 46, 0) == -ETA_EVERSION); p[2] = 1;
    p[3] = 0x00; assert(eta_validate(p, 46, 0) == -ETA_ETYPE);
    p[3] = 0x22; assert(eta_validate(p, 46, 0) == -ETA_ETYPE);
    p[3] = 0x42; assert(eta_validate(p, 46, 0) == -ETA_ETYPE);
    p[3] = ETA_T_HELLO;
    assert(eta_validate(p, 3, 0) == -ETA_EMAGIC);

    /* SPEC 6.2: a TLV running past the payload drops the whole packet. */
    p[12] = 0x0b;    /* NAME claims 11 bytes, 10 remain in a 15-byte payload */
    assert(eta_validate(p, 46, 0) == -ETA_ETLV);
    p[12] = 0x0a;

    /* SPEC 4.3 / 2.3: audio packet claiming more samples than arrived. */
    eta_audio_hdr h = { GEN, 23, 0, 0, 0 };
    eta_audio_hdr_write(p, &h);
    assert(eta_validate(p, 64, 8) == -ETA_ESHORT);           /* needs 24 + 184 */
    h.frames = 4; eta_audio_hdr_write(p, &h);
    assert(eta_validate(p, 64, 8) == 56);                     /* 64 has 8 bytes of padding */
    h.frames = 0; eta_audio_hdr_write(p, &h);
    assert(eta_validate(p, 46, 8) == 24);                     /* A.11 padded */
    assert(eta_validate(p, 23, 8) == -ETA_ESHORT);

    /* SPEC 5.1 / 5.3. */
    assert(eta_bytes_per_frame(ETA_FMT_S16_LE) == 4 && eta_bytes_per_frame(ETA_FMT_S24_3LE) == 6);
    assert(eta_bytes_per_frame(ETA_FMT_S32_LE) == 8 && eta_bytes_per_frame(ETA_FMT_DSD_U32_LE) == 8);
    assert(eta_bytes_per_frame((eta_format)0x05) == 0);
    uint8_t s[16];
    eta_silence(ETA_FMT_DSD_U32_BE, s, 2); for (int i = 0; i < 16; i++) assert(s[i] == 0x69);
    eta_silence(ETA_FMT_S24_3LE, s, 2);    for (int i = 0; i < 12; i++) assert(s[i] == 0x00);
    assert(s[12] == 0x69);                 /* wrote exactly 2 frames */
    printf("ok   validation rules\n");
}

/* The TLV index keeps each tag's last value; join concatenates repeats in order (SPEC 6.2). */
static void tlv_index(void)
{
    uint8_t b[64];
    static const uint8_t v1[] = { 1 }, v2[] = { 2, 3 }, nm[] = { 'a' }, nm2[] = { 'b', 'c' };
    assert(eta_ctrl_begin(b, sizeof b, ETA_T_HELLO, 7) >= 0);
    eta_ctrl_add_tlv(b, sizeof b, ETA_TAG_VERSIONS, v1, 1);
    eta_ctrl_add_tlv(b, sizeof b, ETA_TAG_NAME, nm, 1);
    eta_ctrl_add_tlv(b, sizeof b, ETA_TAG_VERSIONS, v2, 2);
    eta_ctrl_add_tlv(b, sizeof b, ETA_TAG_NAME, nm2, 2);
    int len = eta_ctrl_finish(b);
    eta_tlv_index t;
    memset(&t, 8, sizeof t);   /* what an earlier packet left */
    assert(eta_tlv_index_build(b, (size_t)len, &t) == 0);
    assert(!t.v[ETA_TAG_AHEAD_BYTES] && !t.n[ETA_TAG_AHEAD_BYTES]);
    assert(t.n[ETA_TAG_NAME] == 2 && !memcmp(t.v[ETA_TAG_NAME], "bc", 2));
    assert(!t.v[ETA_TAG_FORMATS]);
    uint8_t j[8];
    assert(eta_tlv_join(b, (size_t)len, ETA_TAG_VERSIONS, j, sizeof j) == 3 && j[0] == 1 && j[1] == 2 && j[2] == 3);
    assert(eta_tlv_join(b, (size_t)len, ETA_TAG_VERSIONS, j, 2) == -ETA_ESPACE);
    assert(eta_tlv_join(b, (size_t)len, ETA_TAG_FORMATS, j, sizeof j) == 0);
    b[ETA_CTRL_HDR + 1] = 200;   /* first TLV now overruns the payload */
    assert(eta_tlv_index_build(b, (size_t)len, &t) == -ETA_ETLV);
    printf("ok   TLV index and list join\n");
}

/* eta_utf8_len: the names status JSON keeps (UTF-8) and replaces (anything else). */
static void utf8(void)
{
    const unsigned char *ok[] = { (const unsigned char *)"A", (const unsigned char *)"\xc3\xa9", (const unsigned char *)"\xe2\x80\x99",
                                  (const unsigned char *)"\xf0\x9f\x8e\xb5" };   /* A, é, ’, 🎵 */
    for (int i = 0; i < 4; i++) assert(eta_utf8_len(ok[i]) == i + 1);
    const char *bad[] = { "\x80", "\xc0\xaf", "\xc3", "\xe2\x80", "\xed\xa0\x80", "\xf4\x90\x80\x80", "\xff", "\xe0\x80\xaf" };
    for (size_t i = 0; i < sizeof bad / sizeof *bad; i++) assert(eta_utf8_len((const unsigned char *)bad[i]) == 0);
    printf("ok   UTF-8 names: kept when valid (é ’ 🎵), refused when stray, truncated, overlong or a surrogate\n");
}

/* Revision 1.12: levels as people type them, in CAPS (an older receiver's too), and as SET sends them. */
static void buffer_levels(void)
{
    assert(eta_buffer_parse("1.5") == 1500 && eta_buffer_parse("20") == 20000 && eta_buffer_parse("500") == 500000 && eta_buffer_parse("0.25") == 250);
    assert(!eta_buffer_parse("") && !eta_buffer_parse("20x") && !eta_buffer_parse("0.2") && !eta_buffer_parse("501") && !eta_buffer_parse("10.5") && !eta_buffer_parse("nan") && !eta_buffer_parse("-3"));
    uint8_t ms[2], us[8], v[4], tag;
    uint32_t least;
    eta_put16(ms, 10);
    eta_put32(us, 1500);
    eta_put32(us + 4, 1000);
    assert(eta_buffer_caps(ms, 2, us, 8, &least) == 1500 && least == 1000);
    assert(eta_buffer_caps(ms, 2, NULL, 0, &least) == 10000 && least == 10000);
    assert(eta_buffer_caps(NULL, 0, NULL, 0, &least) == 50000 && least == 10000);
    assert(eta_buffer_caps(ms, 2, us, 4, &least) == 10000 && least == 10000);   /* not CAPS's length: ignored */
    eta_put32(us, 0);
    assert(eta_buffer_caps(ms, 2, us, 8, &least) == 10000 && least == 10000);
    assert(eta_buffer_set(1500, v, &tag) == 4 && tag == ETA_TAG_BUFFER_US && eta_get32(v) == 1500);
    assert(eta_buffer_set(20000, v, &tag) == 2 && tag == ETA_TAG_BUFFER_MS && eta_get16(v) == 20);
    printf("ok   buffer levels: typed, in CAPS old and new, in SET\n");
}

/* Revision 1.13: USB blocks as people type them. */
static void usb_blocks(void)
{
    assert(eta_block_parse("auto") == 0 && eta_block_parse("0.125") == 125 && eta_block_parse(".25") == 250 && eta_block_parse("0.5") == 500 && eta_block_parse("1") == 1000 && eta_block_parse("2") == 2000 && eta_block_parse("5") == 5000 && eta_block_parse("10") == 10000);
    const char *bad[] = { "", "0", "0.1", "0.375", "1.5", "3", "4", "5.5", "8", "20", "-1", "nan", "inf", "1x", "Auto" };
    for (size_t i = 0; i < sizeof bad / sizeof *bad; i++) assert(eta_block_parse(bad[i]) == -1);
    assert(!eta_block_ok(0) && !eta_block_ok(375) && !eta_block_ok(4000));
    printf("ok   USB blocks: typed\n");
}

/* SPEC 7.5: the largest piece of an update gets through, and comes back whole */
static void update_piece(void)
{
    static uint8_t in[1275], out[1275];
    for (size_t i = 0; i < sizeof in; i++) in[i] = (uint8_t)(i * 7);
    eta_ctrl_begin(b, CAP, ETA_T_UPDATE, SND);
    u8t(ETA_TAG_UPDATE_STEP, 2);
    u32t(ETA_TAG_UPDATE_PLACE, 9000000);
    for (size_t i = 0; i < sizeof in; i += 255) TLV(ETA_TAG_UPDATE_DATA, in + i, 255);
    size_t n = eta_ctrl_finish(b);
    assert(n == 1302 && eta_validate(b, n, 0) == 1302);
    assert(eta_tlv_join(b, n, ETA_TAG_UPDATE_DATA, out, sizeof out) == 1275 && !memcmp(in, out, sizeof in));
    eta_ctrl_begin(b, CAP, ETA_T_UPDATE_STATE, RCV);
    n = eta_ctrl_finish(b);
    assert(eta_validate(b, n, 0) == (int)n);
    printf("ok   UPDATE with 1,275 bytes, UPDATE_STATE\n");
}

/* Revision 1.20 (SPEC 6.3, 7.5): the bytes of the switch, and a CAPS that offers it reads as before to a sender that doesn't know the tags */
static void other_system(void)
{
    static const uint8_t offer[] = { 0x32, 1, 1, 0x33, 6, 'o', 'd', 'e', '-', 'o', 's' };
    static const uint8_t ask[] = { 0x28, 1, 5, 0x33, 6, 'o', 'd', 'e', '-', 'o', 's' };
    eta_ctrl_begin(b, CAP, ETA_T_CAPS, RCV);
    u8t(ETA_TAG_NO_WAY_BACK, 1);
    TLV(ETA_TAG_OTHER_SYSTEM, "ode-os", 6);
    TLV(ETA_TAG_SYSTEM, "beta-os 2.6.0", 13);   /* after them: skipping them must land here */
    size_t n = eta_ctrl_finish(b);
    assert(eta_validate(b, n, 0) == (int)n && !memcmp(b + ETA_CTRL_HDR, offer, sizeof offer));
    eta_tlv_index t;
    assert(!eta_tlv_index_build(b, n, &t) && t.n[ETA_TAG_SYSTEM] == 13 && !memcmp(t.v[ETA_TAG_SYSTEM], "beta-os 2.6.0", 13));

    eta_ctrl_begin(b, CAP, ETA_T_UPDATE, SND);
    u8t(ETA_TAG_UPDATE_STEP, ETA_UPD_SWITCH);
    TLV(ETA_TAG_OTHER_SYSTEM, "ode-os", 6);
    n = eta_ctrl_finish(b);
    assert(n == ETA_CTRL_HDR + sizeof ask && eta_validate(b, n, 0) == (int)n && !memcmp(b + ETA_CTRL_HDR, ask, sizeof ask));
    printf("ok   another system: offered in CAPS, asked for in UPDATE\n");
}

int main(void)
{
    usb_blocks();
    buffer_levels();
    utf8();
    spec_examples();
    round_trips();
    validation_rules();
    tlv_index();
    update_piece();
    other_system();
    printf("all passed\n");
    return 0;
}
