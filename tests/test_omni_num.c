/*
 * ViNext v9.0 OMNI-SYNTHESIS — Pillar 2 test: NUM-3 lossless wire +
 * 4-tier hyper-router (T0 ZTA bypass / T1 handle / T2 MFOTL HDC tunnel /
 * T3 creative awakening) + grammar/num_wire.gbnf structure.
 *
 * Prints `NUMVEC <wire>` fixture lines on stdout for the JavaScript codec
 * cross-check in tests/test_omni_bridge.mjs (C <-> JS bit-exact agreement).
 */
#include "../core/omni_num.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int passed = 0;
static void ok(const char *label) {
    passed++;
    printf("  [PASS %02d] %s\n", passed, label);
}

static void roundtrip(const void *bytes, size_t len, uint8_t domain,
                      uint16_t con, uint16_t stru, uint16_t par,
                      char *wire, size_t cap, const char *label) {
    char back[ON_PAYLOAD_MAX + 1];
    assert(on_encode_bytes(domain, con, stru, par, bytes, len, wire, cap) == 0);
    on_code_t d;
    assert(on_decode(wire, &d) == 0);
    assert(d.domain == domain && d.concept == con &&
           d.structure == stru && d.param == par);
    assert(d.payload_len == len);
    if (len > 0) assert(memcmp(d.payload, bytes, len) == 0);
    if (len > 0) {
        int n = on_decode_text(wire, back, sizeof(back));
        assert(n == (int)len);
        assert(memcmp(back, bytes, len) == 0);
    }
    ok(label);
}

int main(void) {
    static char wire[ON_WIRE_MAX];
    printf("=== ViNext v9.0 — Pillar 2: NUM-3 + hyper_router ===\n");

    /* 1. Verhoeff D5 properties + reference vectors. */
    assert(on_verhoeff_digit("23", 2) == 6);
    assert(on_verhoeff_valid("236", 3));
    assert(!on_verhoeff_valid("237", 3));
    assert(!on_verhoeff_valid("263", 3)); /* transposition rejected */
    {
        /* Exhaustive property: m||V(m) always validates; single-digit
         * mutations of the check digit never do. */
        uint64_t prng = 0x123456789abcdefULL;
        char m[13], full[14];
        for (int it = 0; it < 2000; it++) {
            size_t ml = (size_t)(it % 12u) + 1u;
            for (size_t i = 0; i < ml; i++) {
                prng ^= prng >> 12; prng ^= prng << 25; prng ^= prng >> 27;
                m[i] = (char)('0' + (prng % 10u));
            }
            uint8_t cd = on_verhoeff_digit(m, ml);
            assert(cd <= 9u);
            memcpy(full, m, ml);
            full[ml] = (char)('0' + cd);
            assert(on_verhoeff_valid(full, ml + 1u));
            full[ml] = (char)('0' + ((cd + 1u) % 10u));
            assert(!on_verhoeff_valid(full, ml + 1u));
        }
    }
    ok("Verhoeff D5: 2000-case check-digit property + reference vectors");

    /* 2. Header-only coordinate round-trip (life/schedule domain 1.100). */
    on_code_t c;
    memset(&c, 0, sizeof(c));
    c.domain = ON_DOMAIN_LIFE; c.concept = 100; c.structure = 5; c.param = 42;
    assert(on_encode(&c, wire, sizeof(wire)) == 0);
    assert(strcmp(wire, "1.100.005.042.") == 0 || strncmp(wire, "1.100.005.042.", 14) == 0);
    on_code_t d;
    assert(on_decode(wire, &d) == 0);
    assert(d.payload_len == 0 && d.concept == 100);
    ok("header-only wire round-trip (1.100.xxx)");

    /* 3. Two-digit domains (10..15) round-trip. */
    for (uint8_t dom = 10; dom <= 15; dom++) {
        assert(on_encode_bytes(dom, 1, 2, 3, "x", 1, wire, sizeof(wire)) == 0);
        assert(wire[0] == '1' && wire[1] >= '0' && wire[1] <= '5' && wire[2] == '.');
        assert(on_decode(wire, &d) == 0 && d.domain == dom);
    }
    ok("two-digit domains 10..15 round-trip");

    /* 4. Lossless structural isomorphism over all five pillar domains. */
    const char *code_ast = "fn cong(a: i64, b: i64) -> i64 { return a + b; }";
    const char *nl_vi    = "Xin chào ViNext — tạo hàm cộng a và b";
    const char *nl_ja    = "\xe6\x97\xa5\xe6\x9c\xac\xe8\xaa\x9e\xe3\x81\xa7\xe5\x85\xac\xe5\xbc\x8f\xe3\x82\x92\xe4\xbd\x9c\xe3\x82\x8b";
    const char *sdf_spec = "smin(sphere(p,1.2), box(p,0.4), 0.35)";
    int16_t pcm[64];
    for (int i = 0; i < 64; i++) pcm[i] = (int16_t)(i * 997 - 32000);
    const char *iot_cmd  = "{\"esp32\":\"relay\",\"pin\":23,\"state\":\"on\"}";
    roundtrip(code_ast, strlen(code_ast), ON_DOMAIN_LOGIC, 1, 10, 1,
              wire, sizeof(wire), "domain 0 Logic/Code AST lossless");
    printf("NUMVEC %s\n", wire);
    roundtrip(nl_vi, strlen(nl_vi), ON_DOMAIN_NL, 300, 7, 9,
              wire, sizeof(wire), "domain 2 NL-VI lossless (UTF-8)");
    printf("NUMVEC %s\n", wire);
    roundtrip(nl_ja, strlen(nl_ja), ON_DOMAIN_NL, 301, 7, 9,
              wire, sizeof(wire), "domain 2 NL-JA lossless (UTF-8)");
    printf("NUMVEC %s\n", wire);
    roundtrip(sdf_spec, strlen(sdf_spec), ON_DOMAIN_SDF, 12, 34, 56,
              wire, sizeof(wire), "domain 3 SDF scene lossless");
    printf("NUMVEC %s\n", wire);
    roundtrip(pcm, sizeof(pcm), ON_DOMAIN_AUDIO, 400, 1, 2,
              wire, sizeof(wire), "domain 4 formant PCM lossless (128 B)");
    printf("NUMVEC %s\n", wire);
    roundtrip(iot_cmd, strlen(iot_cmd), ON_DOMAIN_LIFE, 500, 3, 23,
              wire, sizeof(wire), "domain 1 IoT command lossless");
    printf("NUMVEC %s\n", wire);

    /* 5. Degenerate payloads: empty handled as header-only; zeros; max size. */
    uint8_t zeros[64];
    memset(zeros, 0, sizeof(zeros));
    roundtrip(zeros, sizeof(zeros), ON_DOMAIN_LOGIC, 0, 0, 0,
              wire, sizeof(wire), "all-zero 64 B payload lossless");
    uint8_t big[ON_PAYLOAD_MAX];
    for (size_t i = 0; i < ON_PAYLOAD_MAX; i++) big[i] = (uint8_t)(i * 31u + 7u);
    roundtrip(big, sizeof(big), ON_DOMAIN_TELEMETRY, 777, 888, 999,
              wire, sizeof(wire), "max 999 B payload lossless");
    printf("NUMVEC %s\n", wire);
    assert(on_encode_bytes(0, 0, 0, 0, big, ON_PAYLOAD_MAX + 1u, wire, sizeof(wire)) != 0);
    ok("oversized payload rejected (no silent truncation)");

    /* 6. Checksum rejects every single-field tamper class. */
    assert(on_encode_bytes(ON_DOMAIN_NL, 300, 7, 9, "abc", 3, wire, sizeof(wire)) == 0);
    char t[ON_WIRE_MAX];
    /* digit flip in concept */
    strcpy(t, wire); t[3] = (t[3] == '9') ? '8' : (char)(t[3] + 1);
    assert(on_verify(t) == 0);
    /* digit flip in payload cluster */
    strcpy(t, wire);
    char *cl = strstr(t, "~003.");
    assert(cl);
    cl[5] = (cl[5] == '0') ? '1' : (char)(cl[5] - 1);
    assert(on_verify(t) == 0);
    /* adjacent transposition inside a cluster */
    strcpy(t, wire);
    char tmpch = cl[6]; cl[6] = cl[7]; cl[7] = tmpch;
    assert(on_verify(t) == 0);
    /* deletion of one digit */
    strcpy(t, wire);
    memmove(t + 3, t + 4, strlen(t + 4) + 1);
    assert(on_verify(t) == 0);
    /* checksum field itself */
    strcpy(t, wire);
    size_t klen = strlen(t);
    t[klen - 1] = (t[klen - 1] == '0') ? '1' : '0';
    assert(on_verify(t) == 0);
    /* structural garbage */
    assert(on_verify("1.100.005.04") == 0);
    assert(on_verify("16.100.005.042.00") == 0);   /* domain out of range */
    assert(on_verify("1.1000.005.042.00") == 0);   /* wrong cluster width */
    assert(on_verify("") == 0);
    assert(on_verify("hello") == 0);
    ok("chained Verhoeff rejects tamper / transposition / deletion / struct");

    /* 7. Round-trip fuzz: 400 random payloads. */
    uint64_t rng = 0x9e3779b97f4a7c15ULL;
    for (int it = 0; it < 400; it++) {
        rng ^= rng >> 12; rng ^= rng << 25; rng ^= rng >> 27;
        size_t len = (size_t)(rng % 96u) + 1u;
        uint8_t buf[96];
        for (size_t i = 0; i < len; i++) {
            rng ^= rng >> 12; rng ^= rng << 25; rng ^= rng >> 27;
            buf[i] = (uint8_t)(rng >> 32);
        }
        uint8_t dom = (uint8_t)(rng % 16u);
        uint16_t a = (uint16_t)((rng >> 8) % 1000u);
        uint16_t b = (uint16_t)((rng >> 20) % 1000u);
        uint16_t cc = (uint16_t)((rng >> 32) % 1000u);
        assert(on_encode_bytes(dom, a, b, cc, buf, len, wire, sizeof(wire)) == 0);
        on_code_t r;
        assert(on_decode(wire, &r) == 0);
        assert(r.domain == dom && r.concept == a && r.structure == b && r.param == cc);
        assert(r.payload_len == len && memcmp(r.payload, buf, len) == 0);
        /* every payload cluster is exactly 3 digits (1-token shape) */
        const char *pd = strchr(wire, '~');
        assert(pd);
        const char *q = pd + 1;
        q = strchr(q, '.'); assert(q); q++; /* skip LLL */
        q = strchr(q, '.'); assert(q); q++; /* skip NNN */
        while (*q) {
            assert(q[0] >= '0' && q[0] <= '9' && q[1] >= '0' && q[1] <= '9' &&
                   q[2] >= '0' && q[2] <= '9');
            q += 3;
            if (*q == '.') q++; else break;
        }
    }
    ok("400-case lossless fuzz + 3-digit cluster invariant");

    /* 8. hyper_router: T0 dictionary + verified NUM-3 bypass. */
    static hyper_router_t rt;
    hyper_router_init(&rt);
    assert(hyper_router_add_entry(&rt, "hello", "Hello from ViNext v9.0 (0-token)") == 0);
    assert(hyper_router_add_entry(&rt, "xin chào", "Xin chào từ ViNext v9.0 (0-token)") == 0);
    assert(hyper_router_add_entry(&rt, "hello", "Hello (updated)") == 0); /* idempotent */
    assert(rt.dict_len == 2);
    on_request_t rq;
    on_route_t ro;
    memset(&rq, 0, sizeof(rq));
    rq.text = "hello"; rq.now_ms = 1000;
    assert(hyper_router_route(&rt, &rq, &ro) == ON_T0_BYPASS);
    assert(strcmp(ro.local_reply, "Hello (updated)") == 0 && ro.tokens_saved > 0);
    rq.text = "HELLO"; /* ASCII case-insensitive match */
    assert(hyper_router_route(&rt, &rq, &ro) == ON_T0_BYPASS);
    rq.text = "xin chào";
    assert(hyper_router_route(&rt, &rq, &ro) == ON_T0_BYPASS);
    ok("T0 ZTA bypass: dictionary greeter, 0 LLM tokens");

    const char *vn_msg = "mã số tự giải mã";
    assert(on_encode_bytes(ON_DOMAIN_NL, 300, 7, 9, vn_msg, strlen(vn_msg),
                           wire, sizeof(wire)) == 0);
    rq.text = wire; rq.now_ms = 1001;
    assert(hyper_router_route(&rt, &rq, &ro) == ON_T0_BYPASS);
    assert(strncmp(ro.local_reply, vn_msg, strlen(vn_msg)) == 0);
    ok("T0 ZTA bypass: verified NUM-3 decodes in place");

    /* 9. T1 out-of-context handle. */
    char big_text[300];
    memset(big_text, 'x', sizeof(big_text));
    big_text[299] = '\0';
    rq.text = big_text; rq.blob = NULL; rq.hdc = NULL; rq.now_ms = 2000;
    assert(hyper_router_route(&rt, &rq, &ro) == ON_T1_HANDLE);
    assert(strncmp(ro.handle, "H:", 2) == 0 && ro.tokens_saved > 0);
    const on_handle_slot_t *hs = hyper_router_handle(&rt, ro.handle);
    assert(hs && hs->len == 299 && hs->data[0] == 'x' && hs->data[298] == 'x');
    /* fetch by bare number too */
    char bare[8];
    snprintf(bare, sizeof(bare), "%03u", (unsigned)hs->id);
    assert(hyper_router_handle(&rt, bare) == hs);
    assert(hyper_router_handle(&rt, "H:999") == NULL);
    /* raw blob parking */
    uint8_t blob[128];
    for (int i = 0; i < 128; i++) blob[i] = (uint8_t)i;
    rq.text = NULL; rq.blob = blob; rq.blob_len = sizeof(blob); rq.now_ms = 2001;
    assert(hyper_router_route(&rt, &rq, &ro) == ON_T1_HANDLE);
    hs = hyper_router_handle(&rt, ro.handle);
    assert(hs && hs->len == 128 && memcmp(hs->data, blob, 128) == 0);
    ok("T1 handle: 99.4% raw data parked in static RAM, H:xxx pointer");

    /* 10. T2 latent-HDC tunnel under MFOTL audit. */
    static hdc_vec_t v;
    hdc_random(&v, 42);
    hyper_router_set_context(&rt, "alpha", 3000);
    memset(&rq, 0, sizeof(rq));
    rq.hdc = &v; rq.origin_ctx = "alpha"; rq.now_ms = 3001;
    assert(hyper_router_route(&rt, &rq, &ro) == ON_T2_HDC_TUNNEL);
    assert(ro.audit_ok == 1 && ro.tokens_saved > 0);
    /* cross-context poisoning denied */
    rq.origin_ctx = "beta"; rq.now_ms = 3002;
    assert(hyper_router_route(&rt, &rq, &ro) == ON_T2_HDC_TUNNEL);
    assert(ro.audit_ok == 0 && ro.tokens_saved == 0);
    /* recent read_secret blocks tunnel (existing MFOTL policy) */
    hyper_router_set_context(&rt, "gamma", 4000);
    mfotl_record(&rt.audit, 4001, "read_secret", "gamma");
    rq.origin_ctx = "gamma"; rq.now_ms = 4002;
    assert(hyper_router_route(&rt, &rq, &ro) == ON_T2_HDC_TUNNEL);
    assert(ro.audit_ok == 0);
    assert(rt.t2_denied == 2 && rt.t2_hits == 1);
    ok("T2 HDC tunnel: MFOTL blocks cross-context poisoning + secret leak");

    /* 11. T3 creative awakening. */
    memset(&rq, 0, sizeof(rq));
    rq.text = "design an original art style blending SDF forms and formant song";
    rq.now_ms = 5000;
    assert(hyper_router_route(&rt, &rq, &ro) == ON_T3_CREATIVE);
    assert(ro.awaken == 1 && ro.tokens_saved == 0);
    assert(rt.t0_hits >= 3 && rt.t1_hits == 2 && rt.t3_hits == 1);
    printf("  [info] router counters: t0=%llu t1=%llu t2=%llu denied=%llu t3=%llu saved=%llu tok\n",
           (unsigned long long)rt.t0_hits, (unsigned long long)rt.t1_hits,
           (unsigned long long)rt.t2_hits, (unsigned long long)rt.t2_denied,
           (unsigned long long)rt.t3_hits, (unsigned long long)rt.tokens_saved);
    ok("T3 creative awakening: novel task escalates to frontier AI");

    /* 12. grammar/num_wire.gbnf present + structurally sound. */
    FILE *gf = fopen("grammar/num_wire.gbnf", "rb");
    assert(gf);
    char gbuf[4096];
    size_t gn = fread(gbuf, 1, sizeof(gbuf) - 1, gf);
    fclose(gf);
    gbuf[gn] = '\0';
    assert(strstr(gbuf, "root") && strstr(gbuf, "cluster") &&
           strstr(gbuf, "payload") && strstr(gbuf, "domain") &&
           strstr(gbuf, "[0-9]") && strstr(gbuf, "Verhoeff"));
    ok("grammar/num_wire.gbnf present (domain/cluster/payload rules)");

    /* 13. Token estimator sanity (ASCII ~4 chars/token). */
    assert(on_est_tokens(4) == 1 && on_est_tokens(5) == 2 && on_est_tokens(0) == 0);
    ok("0-token accounting estimator");

    printf("=== PILLAR 2 NUM-3: %d PASS ===\n", passed);
    return 0;
}
