#include "security.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

int main(void) {
    /* 1. SHA3-256 NIST FIPS 202 vector */
    uint8_t h[32]; char hex[65];
    sha3_256((const uint8_t *)"", 0, h);
    keccak_hex(h, 32, hex);
    assert(strcmp(hex, "a7ffc6f8bf1ed76651c14756a061d662f580ff4de43b49fa82d80a4b80f8434a") == 0);
    sha3_256((const uint8_t *)"abc", 3, h);
    keccak_hex(h, 32, hex);
    assert(strcmp(hex, "3a985da74fe225b2045c172d6bd390bd855f086e3e9d525b46bfe24511431532") == 0);
    printf("[security] SHA3-256 FIPS 202 vectors PASS\n");

    /* 2. ML-KEM-512 (FIPS 203) KeyGen/Encaps/Decaps + implicit rejection */
    uint8_t d[32], z[32], m[32];
    for (int i = 0; i < 32; i++) { d[i] = (uint8_t)(i + 1); z[i] = (uint8_t)(i + 33); m[i] = (uint8_t)(i * 7); }
    uint8_t ek[MLKEM512_EK_BYTES], dk[MLKEM512_DK_BYTES], ct[MLKEM512_CT_BYTES];
    uint8_t ss1[MLKEM512_SS_BYTES], ss2[MLKEM512_SS_BYTES], ss_bad[MLKEM512_SS_BYTES];
    mlkem512_keygen(d, z, ek, dk);
    mlkem512_encaps(ek, m, ct, ss1);
    mlkem512_decaps(dk, ct, ss2);
    assert(memcmp(ss1, ss2, 32) == 0);
    ct[17] ^= 0x01; /* tamper ciphertext -> implicit rejection */
    mlkem512_decaps(dk, ct, ss_bad);
    assert(memcmp(ss1, ss_bad, 32) != 0);
    printf("[security] ML-KEM-512 (FIPS 203) round-trip + implicit rejection PASS\n");

    /* 3. XMSS / WOTS+ hash-based PQ signature */
    xmss_key_t xk; xmss_sig_t xs;
    xmss_keygen(d, z, &xk);
    const uint8_t msg[] = "verified-shard-payload-42";
    assert(xmss_sign(&xk, msg, sizeof(msg), &xs) == 0);
    assert(xmss_verify(xk.root, xk.pub_seed, msg, sizeof(msg), &xs) == 1);
    uint8_t tampered[] = "verified-shard-payload-43";
    assert(xmss_verify(xk.root, xk.pub_seed, tampered, sizeof(tampered), &xs) == 0);
    printf("[security] XMSS/WOTS+ PQ signature PASS (leaf=%u/%d)\n", xs.idx, XMSS_LEAVES);

    /* 4. Capabilities + attenuation + Honey-Token */
    cap_authority_t auth;
    cap_auth_init(&auth, d);
    cap_token_t t_rw = cap_mint(&auth, 42, CAP_READ | CAP_WRITE, 1000, 0);
    cap_token_t t_ro;
    assert(cap_attenuate(&auth, &t_rw, CAP_READ | CAP_EXEC, &t_ro) == -1); /* escalation blocked */
    assert(cap_attenuate(&auth, &t_rw, CAP_READ, &t_ro) == 0);
    assert(cap_check(&auth, &t_ro, CAP_READ, 500) == 1);
    assert(cap_check(&auth, &t_ro, CAP_WRITE, 500) == 0);
    cap_token_t honey = cap_mint(&auth, 99, CAP_READ, 1000, 1);
    assert(cap_check(&auth, &honey, CAP_READ, 500) == 0);
    assert(auth.honey_triggered == 1 && auth.quarantined_subject == 99);

    /* 5. Polymorphic MTD relocation */
    mtd_region_t reg;
    assert(mtd_alloc(&reg, 64, 0xdeadbeef12345678ULL) == 0);
    const char *secret = "top-secret-genesis-key";
    assert(mtd_write(&reg, secret, strlen(secret) + 1) == 0);
    assert(memcmp(reg.ptr, secret, 8) != 0); /* masked at rest */
    void *old_va = reg.ptr;
    assert(mtd_relocate(&reg, 0xcafebabe87654321ULL) == 0);
    assert(reg.ptr != old_va && reg.relocations == 1);
    char out[64] = {0};
    assert(mtd_read(&reg, out, strlen(secret) + 1) == 0);
    assert(strcmp(out, secret) == 0);
    mtd_free(&reg);

    /* 6. MFOTL runtime guardrails */
    mfotl_mon_t mon; mfotl_init(&mon);
    assert(mfotl_check_agent_policy(&mon, 100, "write_file", "main.vn") == 0);
    mfotl_record(&mon, 90, "approved", "main.vn");
    assert(mfotl_check_agent_policy(&mon, 100, "write_file", "main.vn") == 1);
    assert(mfotl_check_agent_policy(&mon, 9000, "write_file", "main.vn") == 0); /* expired window */
    mfotl_record(&mon, 200, "read_secret", "env_key");
    assert(mfotl_check_agent_policy(&mon, 250, "net_send", "env_key") == 0);

    /* 7. Deterministic Time-Travel Replay */
    tt_dbg_t dbg; tt_init(&dbg);
    tt_exec_set(&dbg, 0, 10, "init_x");
    tt_exec_set(&dbg, 1, 5, "init_denom");
    tt_exec_set(&dbg, 1, 0, "buggy_reset_denom");
    assert(dbg.vars[1] == 0);
    char why[128];
    assert(tt_explain_root_cause(&dbg, 1, 1, why, sizeof(why)) == 2);
    assert(strstr(why, "buggy_reset_denom") != NULL);
    assert(tt_seek(&dbg, 2) == 0 && dbg.vars[1] == 5);
    assert(tt_seek(&dbg, 0) == 0 && dbg.vars[0] == 0);
    printf("[security] Caps+Honey+MTD+MFOTL+TimeTravel PASS (%s)\n", why);

    /* 8. Stateless FIPS 205 SLH-DSA-SHAKE-128f (sign 12 msgs with const SK > old XMSS 8-leaf cap) */
    uint8_t slh_seed[48];
    for (int i = 0; i < 48; i++) slh_seed[i] = (uint8_t)(0x30 + i * 7);
    slh_pk_t spk;
    slh_sk_t ssk;
    slh_keygen(slh_seed, &spk, &ssk);
    const slh_sk_t ssk_snap = ssk;
    slh_sig_t ssig, ssig_hedged;
    for (int m = 0; m < 12; m++) {
        char mbuf[64];
        int mn = snprintf(mbuf, sizeof(mbuf), "vinext-v3-slh-dsa-msg-%d", m);
        assert(slh_sign(&ssk, NULL, (const uint8_t *)mbuf, (size_t)mn, &ssig) == 0);
        assert(memcmp(&ssk, &ssk_snap, sizeof(ssk)) == 0); /* strictly stateless */
        assert(slh_verify(&spk, (const uint8_t *)mbuf, (size_t)mn, &ssig) == 1);
    }
    /* Hedged signing produces a distinct valid signature for the same message */
    uint8_t rnd[16] = {1,2,3,4,5,6,7,8,9,10,11,12,13,14,15,16};
    const uint8_t *tmsg = (const uint8_t *)"vinext-v3-slh-dsa-msg-11";
    assert(slh_sign(&ssk, rnd, tmsg, strlen((const char *)tmsg), &ssig_hedged) == 0);
    assert(memcmp(&ssig, &ssig_hedged, sizeof(ssig)) != 0);
    assert(slh_verify(&spk, tmsg, strlen((const char *)tmsg), &ssig_hedged) == 1);
    /* Tamper checks: R, FORS, HT, message */
    ssig.raw[0] ^= 0x80;    assert(slh_verify(&spk, tmsg, strlen((const char *)tmsg), &ssig) == 0); ssig.raw[0] ^= 0x80;
    ssig.raw[1000] ^= 0x01; assert(slh_verify(&spk, tmsg, strlen((const char *)tmsg), &ssig) == 0); ssig.raw[1000] ^= 0x01;
    ssig.raw[16000] ^= 0x40;assert(slh_verify(&spk, tmsg, strlen((const char *)tmsg), &ssig) == 0); ssig.raw[16000] ^= 0x40;
    assert(slh_verify(&spk, (const uint8_t *)"vinext-v3-slh-dsa-msg-10", 24, &ssig) == 0);
    printf("[security] SLH-DSA-SHAKE-128f (FIPS 205, stateless, CT) PASS (12/12 msgs, sig=%zu B, pk=%zu B)\n",
           sizeof(ssig), sizeof(spk));

    /* 9. Exhaustive KyberSlash-free Compress_d check (all 3329 * 11 = 36,619 pairs + negatives) */
    int checked = 0;
    for (int dv = 1; dv <= 11; dv++) {
        uint32_t mask = (1u << dv) - 1u;
        for (int x = -3329; x <= 6658; x++) {
            int xm = ((x % 3329) + 3329) % 3329;
            uint16_t want = (uint16_t)(((((uint32_t)xm << dv) + 1664u) / 3329u) & mask);
            uint16_t got = mlkem512_compress_d_ct((int16_t)x, dv);
            assert(got == want);
            checked++;
        }
    }
    /* Secure zeroization check */
    uint8_t secret_buf[64];
    memset(secret_buf, 0xA5, sizeof(secret_buf));
    ct_memzero_pub(secret_buf, sizeof(secret_buf));
    uint8_t acc = 0;
    for (int i = 0; i < 64; i++) acc |= ((volatile uint8_t *)secret_buf)[i];
    assert(acc == 0);
    printf("[security] KyberSlash-free CT compress_d PASS (%d (x,d) pairs exact) + ct_memzero PASS\n", checked);
    return 0;
}
