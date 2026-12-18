#ifndef VINEXT_PHANTOM_EDITION_H
#define VINEXT_PHANTOM_EDITION_H

#include <stdint.h>

/* Shared, freestanding-safe contract between Edition 1 (OS) and Edition 2
 * (Launcher). This is an ABI marker and feature manifest, not a claim that the
 * bare-metal kernel itself implements the userspace media/AI algorithms. */
#define VN_PHANTOM_EDITION_ABI 0x02010001u
#define VN_PHANTOM_OS_EDITION 1u
#define VN_PHANTOM_LAUNCHER_EDITION 2u

enum {
    VN_PHANTOM_FEATURE_VOICE_PERSONAS = 1u << 0,
    VN_PHANTOM_FEATURE_MEDIA_PRIVACY = 1u << 1,
    VN_PHANTOM_FEATURE_NTC_WALLPAPER = 1u << 2,
    VN_PHANTOM_FEATURE_ADAPTIVE_DEVICE = 1u << 3,
    VN_PHANTOM_FEATURE_LANGUAGE_DUB = 1u << 4
};

#define VN_PHANTOM_FEATURE_MASK (VN_PHANTOM_FEATURE_VOICE_PERSONAS | \
                                 VN_PHANTOM_FEATURE_MEDIA_PRIVACY | \
                                 VN_PHANTOM_FEATURE_NTC_WALLPAPER | \
                                 VN_PHANTOM_FEATURE_ADAPTIVE_DEVICE | \
                                 VN_PHANTOM_FEATURE_LANGUAGE_DUB)

typedef struct {
    uint32_t abi_version;
    uint32_t os_edition;
    uint32_t launcher_edition;
    uint32_t launcher_feature_mask;
} vn_phantom_edition_contract_t;

#endif
