/* ViNext v10.0 — Pillar 2 test: GENESIS-WIRE (GWP-1.0) */
#include "../core/genesis_wire.h"
#include "../core/omni_num.h"
#include "../security/security.h"

#include <assert.h>
#include <stdio.h>
#include <string.h>

static int npass = 0, nfail = 0;
static void ok(const char *m) { npass++; printf("  [PASS %02d] %s\n", npass, m); }
static void bad(const char *m) { nfail++; printf("  [FAIL] %s\n", m); }

int main(void) {
    printf("=== ViNext v10.0 — Pillar 2: GENESIS-WIRE (GWP-1.0) ===\n");

    /* 1. build -> parse round-trip */
    char line[GWP_LINE_MAX];
    assert(gwp_build(GWP_KIND_PAGE, 1, "page=000&sha=ab12", line, sizeof(line)) == 0);
    gwp_frame_t fr;
    if (gwp_parse(line, &fr) == 0 && fr.seq == 1 &&
        strcmp(fr.kind, "PAGE") == 0 &&
        strcmp(fr.body, "page=000&sha=ab12") == 0)
        ok("build -> parse round-trip (PAGE, seq=1)");
    else bad("build -> parse round-trip");

    /* 2. body with reserved characters survives escaping */
    char l2[GWP_LINE_MAX];
    const char *raw = "a%b|c\nd|e";
    assert(gwp_build(GWP_KIND_SEED, 7, raw, l2, sizeof(l2)) == 0);
    gwp_frame_t f2;
    if (gwp_parse(l2, &f2) == 0 && strcmp(f2.body, raw) == 0)
        ok("percent-escaping lossless for % | CR LF body");
    else bad("escaping lossless");

    /* 3. empty body */
    char l3[GWP_LINE_MAX];
    assert(gwp_build(GWP_KIND_ACKN, 3, "", l3, sizeof(l3)) == 0);
    gwp_frame_t f3;
    if (gwp_parse(l3, &f3) == 0 && f3.body_len == 0)
        ok("empty body round-trip");
    else bad("empty body round-trip");

    /* 4. tamper body -> fail-closed */
    char t1[GWP_LINE_MAX];
    memcpy(t1, line, strlen(line) + 1);
    char *p = strstr(t1, "ab12");
    assert(p);
    p[0] = (p[0] == 'a') ? 'b' : 'a';
    if (gwp_verify(t1) < 0) ok("tampered body rejected (SHA3+Verhoeff)");
    else bad("tampered body accepted");

    /* 5. tamper seal digit -> rejected */
    char t2[GWP_LINE_MAX];
    memcpy(t2, line, strlen(line) + 1);
    size_t L = strlen(t2);
    t2[L - 1] = (t2[L - 1] == '0') ? '1' : '0';
    if (gwp_verify(t2) < 0) ok("tampered seal digit rejected");
    else bad("tampered seal accepted");

    /* 6. tamper seq -> digest mismatch rejected */
    char t3[GWP_LINE_MAX];
    memcpy(t3, line, strlen(line) + 1);
    char *bar = strchr(t3, '|');              /* to KIND field */
    bar = strchr(bar + 1, '|');               /* to SEQ field  */
    if (bar[2] == '1') bar[2] = '2'; else bar[2] = '1';
    if (gwp_verify(t3) < 0) ok("tampered SEQ rejected");
    else bad("tampered SEQ accepted");

    /* 7. wrong version / kind rejected */
    char t4[GWP_LINE_MAX];
    memcpy(t4, line, strlen(line) + 1);
    t4[2] = 'X';                              /* GWX1 */
    if (gwp_verify(t4) < 0) ok("wrong version prefix rejected");
    else bad("wrong version accepted");

    /* 8. kind charset enforced */
    char l5[GWP_LINE_MAX];
    if (gwp_build("pg!e", 1, "x", l5, sizeof(l5)) < 0)
        ok("non-uppercase kind rejected at build");
    else bad("bad kind accepted");

    /* 9. replay window */
    gwp_replay_t rp;
    gwp_replay_init(&rp);
    if (gwp_replay_check(&rp, 100) == 1 &&
        gwp_replay_check(&rp, 100) == 0 &&              /* duplicate */
        gwp_replay_check(&rp, 99) == 0 &&               /* stale */
        gwp_replay_check(&rp, 100 + GWP_REPLAY_WIN) == 1 &&      /* boundary */
        gwp_replay_check(&rp, 100 + 2u * GWP_REPLAY_WIN + 1u) == 0 && /* beyond */
        gwp_replay_check(&rp, 101 + GWP_REPLAY_WIN) == 1 &&      /* still in win */
        gwp_replay_check(&rp, 101 + GWP_REPLAY_WIN) == 0)        /* now dup */
        ok("replay window: dup/stale/beyond fail-closed, forward accepted");
    else bad("replay window semantics");

    /* 10. signed frame: sign -> verify with trusted pk, wrong pk fails */
    uint8_t seed48[48];
    for (int i = 0; i < 48; i++) seed48[i] = (uint8_t)(i * 7 + 1);
    char sframe[GWP_SIGNED_MAX];
    if (gwp_sign(line, seed48, sframe, sizeof(sframe)) != 0) {
        bad("gwp_sign");
    } else {
        /* derive pk hex (same seed -> same pk) */
        slh_pk_t pk; slh_sk_t sk;
        slh_keygen(seed48, &pk, &sk);
        char pkhex[2u * SLH_PK_BYTES + 1];
        for (int i = 0; i < SLH_PK_BYTES; i++) {
            static const char H[] = "0123456789abcdef";
            pkhex[2 * i] = H[pk.raw[i] >> 4];
            pkhex[2 * i + 1] = H[pk.raw[i] & 0xF];
        }
        pkhex[2u * SLH_PK_BYTES] = '\0';

        /* extract carried sig from sframe */
        const char *mark = strstr(sframe, "|S:");
        assert(mark);
        const char *colon = strchr(mark + 3, ':');
        assert(colon);
        char sighex[2u * SLH_SIG_BYTES + 1];
        memcpy(sighex, colon + 1, 2u * SLH_SIG_BYTES);
        sighex[2u * SLH_SIG_BYTES] = '\0';

        if (gwp_verify_signed(sframe, pkhex, sighex) == 0)
            ok("SLH-DSA signed frame verifies with trusted pk");
        else bad("signed frame verify failed");

        /* wrong trusted pk -> reject */
        char badpk[2u * SLH_PK_BYTES + 1];
        memcpy(badpk, pkhex, sizeof(badpk));
        badpk[0] = (badpk[0] == '0') ? '1' : '0';
        if (gwp_verify_signed(sframe, badpk, sighex) < 0)
            ok("wrong trusted pk rejected (fail-closed)");
        else bad("wrong pk accepted");

        /* base parser refuses signed frames (must go through verify_signed) */
        if (gwp_parse(sframe, &fr) < 0)
            ok("gwp_parse refuses unsigned-path on signed frame");
        else bad("gwp_parse accepted signed frame");

        /* corrupt signature -> reject */
        char badsig[2u * SLH_SIG_BYTES + 1];
        memcpy(badsig, sighex, sizeof(badsig));
        badsig[0] = (badsig[0] == '0') ? '1' : '0';
        if (gwp_verify_signed(sframe, pkhex, badsig) < 0)
            ok("corrupt SLH signature rejected");
        else bad("corrupt signature accepted");
    }

    /* 11. oversized body rejected at build */
    char big[GWP_BODY_MAX + 4];
    memset(big, 'x', sizeof(big) - 1);
    big[sizeof(big) - 1] = '\0';
    if (gwp_build(GWP_KIND_PAGE, 1, big, line, sizeof(line)) < 0)
        ok("oversized body rejected (no silent truncation)");
    else bad("oversized body accepted");

    /* 12. digest digits are deterministic + pure decimal */
    char d1[GWP_DIGITS], d2[GWP_DIGITS];
    gwp_digest_digits("PAGE", 42, "hello", d1);
    gwp_digest_digits("PAGE", 42, "hello", d2);
    int dec = 1;
    for (unsigned i = 0; i < GWP_DIGITS; i++) {
        if (d1[i] < '0' || d1[i] > '9') dec = 0;
    }
    if (memcmp(d1, d2, GWP_DIGITS) == 0 && dec)
        ok("SHA3->72-digit decimal digest deterministic + pure digits");
    else bad("digest digits");

    printf("=== GENESIS-WIRE: %d PASS, %d FAIL ===\n", npass, nfail);
    return nfail == 0 ? 0 : 1;
}
