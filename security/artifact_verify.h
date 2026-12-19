#ifndef VINEXT_ARTIFACT_VERIFY_H
#define VINEXT_ARTIFACT_VERIFY_H

#include "security.h"
#include <string.h>

#define VN_MODULE_MAX_BYTES 16384u
#define VN_MODULE_SIGNATURE_BYTES (4u + SLH_PK_BYTES + SLH_SIG_BYTES)
#define VN_OTA_MAX_BYTES (16u * 1024u * 1024u)
#define VN_OTA_HEADER_BYTES (116u + SLH_SIG_BYTES)

static inline void vn_module_commit(const uint8_t *data, size_t len, uint8_t msg[64]) {
    memset(msg, 0, 32);
    memcpy(msg, "ViNext 0-libc module v1", sizeof("ViNext 0-libc module v1") - 1u);
    sha3_256(data, len, msg + 32);
}

/* Caller supplies a trusted public key; an embedded key never establishes trust. */
static inline int vn_module_verify(const uint8_t *data, size_t len, const uint8_t *sig, size_t sig_len,
                                   const slh_pk_t *trusted) {
    if (!data || !sig || !trusted || len == 0 || len > VN_MODULE_MAX_BYTES ||
        sig_len != VN_MODULE_SIGNATURE_BYTES || memcmp(sig, "VNM1", 4) != 0 ||
        memcmp(sig + 4, trusted->raw, SLH_PK_BYTES) != 0) return 0;
    uint8_t msg[64];
    slh_sig_t detached;
    memcpy(detached.raw, sig + 4 + SLH_PK_BYTES, SLH_SIG_BYTES);
    vn_module_commit(data, len, msg);
    return slh_verify(trusted, msg, sizeof(msg), &detached) == 1;
}

static inline uint32_t vn_artifact_le32(const uint8_t *p) {
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

/* Verifies publisher and compressed operations only. It does not establish
 * that the installed base or reconstructed target matches the signed hashes. */
static inline int vn_ota_verify_envelope(const uint8_t *data, size_t len, const slh_pk_t *trusted) {
    if (!data || !trusted || len <= VN_OTA_HEADER_BYTES || len > VN_OTA_MAX_BYTES ||
        memcmp(data, "VNDT", 4) != 0 || vn_artifact_le32(data + 4) != 1u ||
        vn_artifact_le32(data + 12) > VN_OTA_MAX_BYTES || vn_artifact_le32(data + 16) != len - VN_OTA_HEADER_BYTES)
        return 0;
    uint8_t digest[32];
    sha3_256(data + VN_OTA_HEADER_BYTES, len - VN_OTA_HEADER_BYTES, digest);
    if (memcmp(digest, data + 84, 32) != 0) return 0;
    slh_sig_t sig;
    memcpy(sig.raw, data + 116, SLH_SIG_BYTES);
    return slh_verify(trusted, data, 116, &sig) == 1;
}
#endif
