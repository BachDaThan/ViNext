/* Hash-based Post-Quantum Signature (WOTS+ w=16 + Merkle Tree, SHA3-256) */
#include "security.h"
#include <string.h>

static void wots_chain(uint8_t out[32], const uint8_t in[32], const uint8_t pub_seed[32],
                       uint32_t leaf, uint32_t chain_i, int start, int steps) {
    memcpy(out, in, 32);
    uint8_t buf[32 + 32 + 12];
    memcpy(buf + 32, pub_seed, 32);
    for (int s = start; s < start + steps; s++) {
        memcpy(buf, out, 32);
        buf[64] = (uint8_t)leaf; buf[65] = (uint8_t)(leaf >> 8);
        buf[66] = (uint8_t)chain_i; buf[67] = (uint8_t)(chain_i >> 8);
        buf[68] = (uint8_t)s; buf[69] = 0x57; /* domain sep 'W' */
        memset(buf + 70, 0, 6);
        sha3_256(buf, sizeof(buf), out);
    }
}

static void wots_sk_elem(const uint8_t sk_seed[32], uint32_t leaf, uint32_t i, uint8_t out[32]) {
    uint8_t buf[40];
    memcpy(buf, sk_seed, 32);
    buf[32] = (uint8_t)leaf; buf[33] = (uint8_t)(leaf >> 8);
    buf[34] = (uint8_t)i;    buf[35] = (uint8_t)(i >> 8);
    buf[36] = 0x53; buf[37] = 0x4b; buf[38] = 0; buf[39] = 0;
    sha3_256(buf, sizeof(buf), out);
}

static void wots_digits(const uint8_t digest[32], uint8_t dig[WOTS_LEN]) {
    int csum = 0;
    for (int i = 0; i < 32; i++) {
        dig[2 * i]     = (uint8_t)(digest[i] >> 4);
        dig[2 * i + 1] = (uint8_t)(digest[i] & 15);
        csum += (15 - dig[2 * i]) + (15 - dig[2 * i + 1]);
    }
    dig[64] = (uint8_t)((csum >> 8) & 15);
    dig[65] = (uint8_t)((csum >> 4) & 15);
    dig[66] = (uint8_t)(csum & 15);
}

static void wots_leaf_pk(const uint8_t sk_seed[32], const uint8_t pub_seed[32], uint32_t leaf, uint8_t pk[32]) {
    uint8_t all[WOTS_LEN * 32], sk[32];
    for (uint32_t i = 0; i < WOTS_LEN; i++) {
        wots_sk_elem(sk_seed, leaf, i, sk);
        wots_chain(all + i * 32, sk, pub_seed, leaf, i, 0, 15);
    }
    sha3_256(all, sizeof(all), pk);
}

static void merkle_parent(const uint8_t l[32], const uint8_t r[32], const uint8_t pub_seed[32],
                          int level, uint32_t idx, uint8_t out[32]) {
    uint8_t buf[32 * 3 + 4];
    memcpy(buf, pub_seed, 32);
    memcpy(buf + 32, l, 32);
    memcpy(buf + 64, r, 32);
    buf[96] = (uint8_t)level; buf[97] = (uint8_t)idx; buf[98] = 0x4d; buf[99] = 0;
    sha3_256(buf, sizeof(buf), out);
}

static void build_tree(const uint8_t sk_seed[32], const uint8_t pub_seed[32],
                       uint8_t tree[XMSS_H + 1][XMSS_LEAVES][32]) {
    for (uint32_t i = 0; i < XMSS_LEAVES; i++) wots_leaf_pk(sk_seed, pub_seed, i, tree[0][i]);
    for (int lv = 0; lv < XMSS_H; lv++) {
        uint32_t cnt = XMSS_LEAVES >> (lv + 1);
        for (uint32_t i = 0; i < cnt; i++) {
            merkle_parent(tree[lv][2 * i], tree[lv][2 * i + 1], pub_seed, lv + 1, i, tree[lv + 1][i]);
        }
    }
}

void xmss_keygen(const uint8_t sk_seed[32], const uint8_t pub_seed[32], xmss_key_t *key) {
    uint8_t tree[XMSS_H + 1][XMSS_LEAVES][32];
    memcpy(key->sk_seed, sk_seed, 32);
    memcpy(key->pub_seed, pub_seed, 32);
    key->next_idx = 0;
    build_tree(sk_seed, pub_seed, tree);
    memcpy(key->root, tree[XMSS_H][0], 32);
}

int xmss_sign(xmss_key_t *key, const uint8_t *msg, size_t len, xmss_sig_t *sig) {
    if (key->next_idx >= XMSS_LEAVES) return -1;
    uint32_t idx = key->next_idx++;
    uint8_t digest[32], dig[WOTS_LEN], sk[32];
    sha3_256(msg, len, digest);
    wots_digits(digest, dig);
    sig->idx = idx;
    for (uint32_t i = 0; i < WOTS_LEN; i++) {
        wots_sk_elem(key->sk_seed, idx, i, sk);
        wots_chain(sig->wots_sig[i], sk, key->pub_seed, idx, i, 0, dig[i]);
    }
    uint8_t tree[XMSS_H + 1][XMSS_LEAVES][32];
    build_tree(key->sk_seed, key->pub_seed, tree);
    uint32_t cur = idx;
    for (int lv = 0; lv < XMSS_H; lv++) {
        memcpy(sig->auth_path[lv], tree[lv][cur ^ 1u], 32);
        cur >>= 1;
    }
    return 0;
}

int xmss_verify(const uint8_t root[32], const uint8_t pub_seed[32],
                const uint8_t *msg, size_t len, const xmss_sig_t *sig) {
    if (sig->idx >= XMSS_LEAVES) return 0;
    uint8_t digest[32], dig[WOTS_LEN], all[WOTS_LEN * 32], node[32];
    sha3_256(msg, len, digest);
    wots_digits(digest, dig);
    for (uint32_t i = 0; i < WOTS_LEN; i++) {
        wots_chain(all + i * 32, sig->wots_sig[i], pub_seed, sig->idx, i, dig[i], 15 - dig[i]);
    }
    sha3_256(all, sizeof(all), node);
    uint32_t cur = sig->idx;
    for (int lv = 0; lv < XMSS_H; lv++) {
        if (cur & 1u) merkle_parent(sig->auth_path[lv], node, pub_seed, lv + 1, cur >> 1, node);
        else          merkle_parent(node, sig->auth_path[lv], pub_seed, lv + 1, cur >> 1, node);
        cur >>= 1;
    }
    uint8_t diff = 0;
    for (int i = 0; i < 32; i++) diff |= (uint8_t)(node[i] ^ root[i]);
    return diff == 0;
}
