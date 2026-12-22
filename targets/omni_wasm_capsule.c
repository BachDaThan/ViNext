/*
 * targets/omni_wasm_capsule.c — ViNext v9.1 · VINEXT-OMNI-CAPSULE · Item 1.
 *
 * The sandbox-portable Wasm module `vinext_omni.component.wasm`
 * (component envelope per the repo's vn_transpile convention: WASI 0.3 /
 * Core Wasm 1.0 header + core module + `vinext.wit` custom section):
 *
 *   NUM-3 lossless codec           core/omni_num.c          (Pillar 2)
 *   SOMA-PULSE embodiment codec    core/soma_interoception.c (Pillar 5)
 *   OMNI-LEXICON seed (fileless)   ai_train/omni_lexicon.c  (Pillar 3)
 *   SLH-DSA-SHAKE-128f verify      security/pq_sig.c         (Pillar 6)
 *
 * 0 imports (pure compute — WebAssembly.validate must pass with {} imports),
 * 0 I/O,0 system calls: callers write inputs into exported linear-memory
 * scratch regions and read JSON/wires back out. Runs inside the ChatGPT /
 * Claude / E2B / Node / Wasmtime / browser sandboxes where ELF/PE execution
 * is blocked. Build: targets/wasm_shim.c + the codec TUs, zig cc -target
 * wasm32-freestanding (see Makefile omni_wasm_gen; zig comes from the
 * `ziglang` PyPI wheel —0 LLVM,0 GCC,0 non-libc system deps).
 *
 * Scratch layout (exported bases — linker may reorder statics, so each
 * region exports its own base; regions are NOT contiguous):
 *   omni_in_base   [4096]    input bytes (wires, terms)
 *   omni_out_base  [8192]    output bytes (JSON, wires, index bytes)
 *   omni_pk_base   [32]      SLH-DSA public key
 *   omni_sig_base  [17088]   SLH-DSA-SHAKE-128f signature
 *   omni_msg_base  [65536]   signed message bytes
 */
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#include "ai_train/omni_lexicon.h"
#include "compression/compression.h"
#include "core/omni_num.h"
#include "core/soma_interoception.h"
#include "security/security.h"

#define CAP_IN_BYTES   4096u
#define CAP_OUT_BYTES  8192u
#define CAP_MSG_BYTES  65536u

static uint8_t g_in[CAP_IN_BYTES];
static uint8_t g_out[CAP_OUT_BYTES];
static uint8_t g_pk[SLH_PK_BYTES];
static uint8_t g_sig[SLH_SIG_BYTES];
static uint8_t g_msg[CAP_MSG_BYTES];
static omni_lexicon_t g_lx;
static uint8_t g_lexbuf[24u * 1024u];   /* decompressed ZIP-tail lexicon image */
static int g_ready;

/* sha3-256 of ol_index_bytes() right after ol_seed_all() — canonical seeds
 * are fixed, so this is a constant fingerprint; regenerated via the native
 * helper build (`-DNATIVE_HELPER`). */
/* 9a2e5fe1f3c42600428ea136a888f9f3e11319277ab9d1ba9b78d1a4cdab6b7b =
 * sha3-256(ol_index_bytes) after ol_seed_all (1794 B).
 * Regenerate with the NATIVE_HELPER build (Makefile: omni_wasm_index). */
static const uint8_t g_index_sha3[32] = {
    0x9a, 0x2e, 0x5f, 0xe1, 0xf3, 0xc4, 0x26, 0x00,
    0x42, 0x8e, 0xa1, 0x36, 0xa8, 0x88, 0xf9, 0xf3,
    0xe1, 0x13, 0x19, 0x27, 0x7a, 0xb9, 0xd1, 0xba,
    0x9b, 0x78, 0xd1, 0xa4, 0xcd, 0xab, 0x6b, 0x7b
};

static int cap_u64(char *o, size_t cap, size_t *used, uint64_t v) {
    char t[24]; size_t n = 0;
    do { t[n++] = (char)('0' + (v % 10u)); v /= 10u; } while (v);
    if (*used + n >= cap) return -1;
    for (size_t i = 0; i < n; i++) o[(*used)++] = t[n - 1 - i];
    return 0;
}
static int cap_str(char *o, size_t cap, size_t *used, const char *s) {
    size_t n = strlen(s);
    if (*used + n >= cap) return -1;
    memcpy(o + *used, s, n);
    *used += n;
    return 0;
}

/* ---- exported bases ---- */
__attribute__((export_name("omni_in_base")))  const uint8_t *omni_in_base(void)  { return g_in; }
__attribute__((export_name("omni_out_base"))) const uint8_t *omni_out_base(void) { return g_out; }
/* Statics are NOT guaranteed contiguous (linker reorders) — export each base. */
__attribute__((export_name("omni_pk_base")))   const uint8_t *omni_pk_base(void)   { return g_pk; }
__attribute__((export_name("omni_sig_base")))  const uint8_t *omni_sig_base(void)  { return g_sig; }
__attribute__((export_name("omni_msg_base")))  const uint8_t *omni_msg_base(void)  { return g_msg; }

/* ---- lifecycle ---- */
__attribute__((export_name("omni_init")))
int omni_init(void) {
    if (g_ready) return 0;
    memset(&g_lx, 0, sizeof(g_lx));
    ol_init(&g_lx, "");
    if (ol_seed_all(&g_lx) != 0) return -1;
    g_ready = 1;
    return 0;
}

__attribute__((export_name("omni_version")))
int omni_version(int out_off, int cap) {
    static const char *v = "{\"module\":\"vinext_omni.component.wasm\","
                           "\"spec\":\"vitessence9.1-capsule\",\"capsule\":1,"
                           "\"features\":[\"num3\",\"soma\",\"lexicon\",\"slh-dsa-shake-128f\"],"
                           "\"imports\":0}";
    if (out_off < 0 || cap <= 1) return -1;
    size_t n = strlen(v);
    if ((size_t)cap - 1 < n) n = (size_t)cap - 1;
    memcpy(&g_out[0], v, n);
    g_out[n] = 0;
    (void)out_off; /* outputs always start at omni_out_base() */
    return (int)n;
}

/* ---- NUM-3 (Pillar 2) ---- */
__attribute__((export_name("omni_num3_decode")))
int omni_num3_decode(int len) {
    if (!g_ready && omni_init() != 0) return -50;
    if (len < 0 || (size_t)len >= CAP_IN_BYTES) return -1;
    g_in[len] = 0;
    on_code_t c;
    memset(&c, 0, sizeof(c));
    int rc = on_decode((const char *)g_in, &c);
    if (rc != 0) return rc;
    size_t u = 0;
    if (cap_str((char *)g_out, CAP_OUT_BYTES, &u, "{\"ok\":1,\"domain\":")) return -2;
    if (cap_u64((char *)g_out, CAP_OUT_BYTES, &u, c.domain)) return -2;
    if (cap_str((char *)g_out, CAP_OUT_BYTES, &u, ",\"concept\":")) return -2;
    if (cap_u64((char *)g_out, CAP_OUT_BYTES, &u, c.concept)) return -2;
    if (cap_str((char *)g_out, CAP_OUT_BYTES, &u, ",\"structure\":")) return -2;
    if (cap_u64((char *)g_out, CAP_OUT_BYTES, &u, c.structure)) return -2;
    if (cap_str((char *)g_out, CAP_OUT_BYTES, &u, ",\"param\":")) return -2;
    if (cap_u64((char *)g_out, CAP_OUT_BYTES, &u, c.param)) return -2;
    if (cap_str((char *)g_out, CAP_OUT_BYTES, &u, ",\"payload_len\":")) return -2;
    if (cap_u64((char *)g_out, CAP_OUT_BYTES, &u, c.payload_len)) return -2;
    if (cap_str((char *)g_out, CAP_OUT_BYTES, &u, "}")) return -2;
    g_out[u] = 0;
    return (int)u;
}

__attribute__((export_name("omni_num3_encode")))
int omni_num3_encode(int domain, int concept, int structure, int param) {
    if (!g_ready && omni_init() != 0) return -50;
    if (domain < 0 || domain > 255 || concept < 0 || concept > 999 ||
        structure < 0 || structure > 999 || param < 0 || param > 999) return -2;
    on_code_t c;
    memset(&c, 0, sizeof(c));
    c.domain = (uint8_t)domain;
    c.concept = (uint16_t)concept;
    c.structure = (uint16_t)structure;
    c.param = (uint16_t)param;
    c.payload_len = 0;
    int rc = on_encode(&c, (char *)g_out, CAP_OUT_BYTES);
    if (rc != 0) return rc;
    return (int)strlen((char *)g_out);
}

/* ---- SOMA-PULSE (Pillar 5) ---- */
__attribute__((export_name("omni_soma_decode")))
int omni_soma_decode(int len) {
    if (len < 0 || (size_t)len >= CAP_IN_BYTES) return -1;
    g_in[len] = 0;
    soma_vec_t v;
    memset(&v, 0, sizeof(v));
    int rc = soma_pulse_decode((const char *)g_in, &v);
    if (rc != 0) return rc;
    size_t u = 0;
    if (cap_str((char *)g_out, CAP_OUT_BYTES, &u, "{\"ok\":1,\"soph\":")) return -2;
    if (cap_u64((char *)g_out, CAP_OUT_BYTES, &u, v.soph)) return -2;
    if (cap_str((char *)g_out, CAP_OUT_BYTES, &u, ",\"temp_centi\":")) return -2;
    if (cap_u64((char *)g_out, CAP_OUT_BYTES, &u, (uint64_t)(int64_t)v.temp_centi)) return -2;
    if (cap_str((char *)g_out, CAP_OUT_BYTES, &u, ",\"energy_permille\":")) return -2;
    if (cap_u64((char *)g_out, CAP_OUT_BYTES, &u, v.energy_permille)) return -2;
    if (cap_str((char *)g_out, CAP_OUT_BYTES, &u, ",\"heart_bpm\":")) return -2;
    if (cap_u64((char *)g_out, CAP_OUT_BYTES, &u, v.heart_bpm)) return -2;
    if (cap_str((char *)g_out, CAP_OUT_BYTES, &u, ",\"pressure_mmhg\":")) return -2;
    if (cap_u64((char *)g_out, CAP_OUT_BYTES, &u, v.pressure_mmhg)) return -2;
    if (cap_str((char *)g_out, CAP_OUT_BYTES, &u, ",\"frag_permille\":")) return -2;
    if (cap_u64((char *)g_out, CAP_OUT_BYTES, &u, v.frag_permille)) return -2;
    if (cap_str((char *)g_out, CAP_OUT_BYTES, &u, ",\"battery_permille\":")) return -2;
    if (cap_u64((char *)g_out, CAP_OUT_BYTES, &u, v.battery_permille)) return -2;
    if (cap_str((char *)g_out, CAP_OUT_BYTES, &u, "}")) return -2;
    g_out[u] = 0;
    return (int)u;
}

__attribute__((export_name("omni_soma_encode")))
int omni_soma_encode(int soph, int temp_centi, int energy, int heart,
                     int pressure, int frag, int battery) {
    soma_vec_t v;
    memset(&v, 0, sizeof(v));
    v.soph = (uint8_t)soph;
    v.temp_centi = (int16_t)temp_centi;
    v.energy_permille = (uint16_t)energy;
    v.heart_bpm = (uint16_t)heart;
    v.pressure_mmhg = (uint16_t)pressure;
    v.frag_permille = (uint8_t)frag;
    v.battery_permille = (uint16_t)battery;
    int rc = soma_pulse_encode(&v, (char *)g_out, CAP_OUT_BYTES);
    if (rc != 0) return rc;
    return (int)strlen((char *)g_out);
}

/* ---- OMNI-LEXICON seeds (Pillar 3, fileless) ---- */
__attribute__((export_name("omni_lexicon_lookup")))
int omni_lexicon_lookup(int len) {
    if (!g_ready && omni_init() != 0) return -50;
    if (len < 0 || (size_t)len >= CAP_IN_BYTES) return -1;
    g_in[len] = 0;
    const char *term = (const char *)g_in;
    for (size_t i = 0; i < g_lx.count; i++) {
        const ol_entry_t *e = &g_lx.entries[i];
        if (!e->alive || strcmp(e->term, term) != 0) continue;
        size_t u = 0;
        if (cap_str((char *)g_out, CAP_OUT_BYTES, &u, "{\"ok\":1,\"term\":\"")) return -2;
        if (cap_str((char *)g_out, CAP_OUT_BYTES, &u, e->term)) return -2;
        if (cap_str((char *)g_out, CAP_OUT_BYTES, &u, "\",\"domain\":")) return -2;
        if (cap_u64((char *)g_out, CAP_OUT_BYTES, &u, e->domain)) return -2;
        if (cap_str((char *)g_out, CAP_OUT_BYTES, &u, ",\"concept\":")) return -2;
        if (cap_u64((char *)g_out, CAP_OUT_BYTES, &u, e->concept)) return -2;
        if (cap_str((char *)g_out, CAP_OUT_BYTES, &u, ",\"structure\":")) return -2;
        if (cap_u64((char *)g_out, CAP_OUT_BYTES, &u, e->structure)) return -2;
        if (cap_str((char *)g_out, CAP_OUT_BYTES, &u, ",\"param\":")) return -2;
        if (cap_u64((char *)g_out, CAP_OUT_BYTES, &u, e->param)) return -2;
        if (cap_str((char *)g_out, CAP_OUT_BYTES, &u, ",\"layer\":")) return -2;
        if (cap_u64((char *)g_out, CAP_OUT_BYTES, &u, e->layer)) return -2;
        if (cap_str((char *)g_out, CAP_OUT_BYTES, &u, "}")) return -2;
        g_out[u] = 0;
        return (int)u;
    }
    return -3; /* unknown term — fail-closed, no empty success */
}

__attribute__((export_name("omni_lexicon_count")))
int omni_lexicon_count(void) {
    if (!g_ready && omni_init() != 0) return -50;
    return (int)g_lx.count;
}

__attribute__((export_name("omni_lex_index")))
int omni_lex_index(void) {
    /* Canonical index bytes (what ol_sign_index / ol_verify_index sign). */
    if (!g_ready && omni_init() != 0) return -50;
    size_t n = ol_index_bytes(&g_lx, (char *)g_out, CAP_OUT_BYTES);
    if (n == 0) return -1;
    return (int)n;
}

__attribute__((export_name("omni_lex_load_verify")))
int omni_lex_load_verify(int comp_len) {
    /* ZIP-tail offline verify (Item 2a): compressed image at omni_msg_base(),
     * pk at omni_pk_base(), sig at omni_sig_base(). Decompress → ol_load_mem
     * → ol_verify_index. Fail-closed: any corruption returns <0. */
    if (comp_len <= 0 || (size_t)comp_len > 65536u) return -1;
    size_t dlen = lz77_rans_decompress(g_msg, (size_t)comp_len,
                                       g_lexbuf, sizeof(g_lexbuf) - 1);
    if (dlen == 0 || dlen >= sizeof(g_lexbuf)) return -2;
    g_lexbuf[dlen] = 0;
    memset(&g_lx, 0, sizeof(g_lx));
    ol_init(&g_lx, "");
    if (ol_load_mem(&g_lx, (const char *)g_lexbuf, dlen) != 0) return -3;
    slh_pk_t pk;
    slh_sig_t sig;
    memcpy(pk.raw, g_pk, SLH_PK_BYTES);
    memcpy(sig.raw, g_sig, SLH_SIG_BYTES);
    int ok = ol_verify_index(&g_lx, pk.raw, sig.raw);
    g_ready = 1; /* tail image == seed image (same index) */
    return ok ? (int)dlen : -4;
}

__attribute__((export_name("omni_lexicon_selfcheck")))
int omni_lexicon_selfcheck(void) {
    if (!g_ready && omni_init() != 0) return -50;
    char idx[4096];
    size_t n = ol_index_bytes(&g_lx, idx, sizeof(idx));
    if (n == 0) return -1;
    uint8_t h[32];
    sha3_256((const uint8_t *)idx, n, h);
    return memcmp(h, g_index_sha3, 32) == 0 ? (int)n : -2;
}

/* ---- SLH-DSA-SHAKE-128f offline verify (Pillar 6) ---- */
/* pk at sig_base+0, sig at sig_base+32, msg at sig_base+32+17088.
 * Returns1 = valid, <=0 = invalid/fail-closed. */
__attribute__((export_name("omni_slh_verify")))
int omni_slh_verify(int msg_len) {
    if (msg_len < 0 || (size_t)msg_len > CAP_MSG_BYTES) return -1;
    slh_pk_t pk;
    slh_sig_t sig;
    memcpy(pk.raw, g_pk, SLH_PK_BYTES);
    memcpy(sig.raw, g_sig, SLH_SIG_BYTES);
    /* slh_verify: 1 = valid, 0 = invalid (ct_memeq convention) */
    int ok = slh_verify(&pk, g_msg, (size_t)msg_len, &sig);
    return ok == 1 ? 1 : -2;
}

#ifdef NATIVE_HELPER
/* Native build helper: prints sha3-256(ol_index_bytes) after seed_all so the
 * selfcheck constant can be regenerated (Makefile: omni_wasm_index). */
#include <stdio.h>
int main(void) {
    if (omni_init() != 0) { fprintf(stderr, "seed failed\n"); return 1; }
    char idx[4096];
    size_t n = ol_index_bytes(&g_lx, idx, sizeof(idx));
    uint8_t h[32];
    sha3_256((const uint8_t *)idx, n, h);
    printf("index_bytes=%zu sha3=", n);
    for (int i = 0; i < 32; i++) printf("%02x", h[i]);
    printf("\n");
    return 0;
}
#endif
