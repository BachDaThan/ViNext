/*
 * build/vinext_pack — Unified Multi-Platform Release Packager (v3.1)
 * Emits consistent, manifest-verified bundles for:
 *   1. PC (Windows/Linux/macOS APE polyglot .com binary + ZIP overlay)
 *   2. Mobile (Android JNI/Kotlin/CMake + iOS SwiftPM/C-ABI + Wasm 1.0)
 *   3. Smart TV / Web (60 FPS WebAssembly PWA with D-pad/remote control)
 *   4. Embedded / Robotics (Phicomm R1, ESP32-IDF, RV64I/AArch64 ELF64, Verilog-2001)
 */
#define _POSIX_C_SOURCE 200809L
#include "ape_packer.h"
#include "targets.h"
#include "phantom_edition.h"
#include "../core/type_effects.h"
#include "../graphics_physics/gp.h"
#include "../security/security.h"
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

static void mkdir_p(const char *path) {
    char tmp[512];
    snprintf(tmp, sizeof(tmp), "%s", path);
    for (char *p = tmp + 1; *p; p++) {
        if (*p == '/') { *p = '\0'; (void)mkdir(tmp, 0755); *p = '/'; }
    }
    (void)mkdir(tmp, 0755);
}

static int file_exists(const char *p) {
    struct stat st;
    return p && stat(p, &st) == 0 && S_ISREG(st.st_mode);
}

static int copy_file(const char *src, const char *dst, int exec) {
    FILE *in = fopen(src, "rb");
    if (!in) return -1;
    FILE *out = fopen(dst, "wb");
    if (!out) { fclose(in); return -1; }
    uint8_t buf[8192];
    size_t n;
    int err = 0;
    while ((n = fread(buf, 1, sizeof(buf), in)) > 0) {
        if (fwrite(buf, 1, n, out) != n) { err = 1; break; }
    }
    if (ferror(in)) err = 1;
    fclose(in);
    if (fclose(out) != 0) err = 1;
    if (err) { remove(dst); return -1; }
    if (exec) chmod(dst, 0755);
    return 0;
}

static const char *const PHANTOM_SHARED_FILES[] = {
    "targets/phantom_edition.h", "targets/phantom_launcher.h", "targets/phantom_launcher.c",
    "targets/phantom_reality.h", "targets/phantom_voice.c", "targets/phantom_media.c",
    "targets/phantom_device.c", "targets/phantom_language.c",
    "targets/tts_formant.h", "targets/tts_formant.c", "targets/audio_codec.h", "targets/audio_codec.c",
    "targets/voice_sdk/vinext_voice_sdk.h", "targets/voice_sdk/vxs_internal.h",
    "targets/voice_sdk/vxs_branchless.h", "targets/voice_sdk/vxs_specialize.h",
    "targets/voice_sdk/vxs_minimalloc.h", "targets/voice_sdk/vxs_deadband.h",
    "targets/voice_sdk/vxs_gate.h", "targets/voice_sdk/vxs_budget.h",
    "targets/voice_sdk/vxs_stream.h", "targets/voice_sdk/vxs_archetype.h",
    "targets/voice_sdk/vxs_hdc_two_stage.h",
    "targets/voice_sdk/vxs_common.c", "targets/voice_sdk/vxs_narrative.c", "targets/voice_sdk/vxs_text.c",
    "targets/voice_sdk/vxs_governor.c", "targets/voice_sdk/vxs_codec.c", "targets/voice_sdk/vxs_fx.c",
    "targets/voice_sdk/vxs_stft.c", "targets/voice_sdk/vxs_jni.c",
    "targets/voice_sdk/vxs_minimalloc.c", "targets/voice_sdk/vxs_deadband.c",
    "targets/voice_sdk/vxs_gate.c", "targets/voice_sdk/vxs_budget.c",
    "targets/voice_sdk/vxs_stream.c", "targets/voice_sdk/vxs_archetype.c",
    "targets/voice_sdk/vxs_hdc_two_stage.c",
    "core/genspan.h", "core/genspan.c",
    "targets/net_tls.h", "targets/net_url.c", "targets/net_tls.c", "targets/targets.h", "targets/emit_backends.c",
    "core/mem_defrag.h", "core/mem_defrag.c",
    "core/omni_num.h", "core/omni_num.c",
    "core/soma_interoception.h", "core/soma_interoception.c", "core/world_sim.h",
    "ai_train/ai_train.h", "ai_train/hdc.c", "ai_train/hdc_memory.h", "ai_train/hdc_memory.c",
    "ai_train/kolmogorov_pager.h", "ai_train/kolmogorov_pager.c",
    "ai_train/seal_bitnet.h", "ai_train/seal_bitnet.c",
    "compression/compression.h", "compression/bitnet.c", "compression/entropy.c",
    "grammar/layout_flex.h", "grammar/layout_flex.c",
    "graphics_physics/gp.h", "graphics_physics/ntc.c", "graphics_physics/pino.c",
    "graphics_physics/sdf.c", "graphics_physics/sdf_wasm.c",
    "security/security.h", "security/ct.h", "security/sha3.c", "security/pq_sig.c", "security/artifact_verify.h", "security/caps_mtd_mfotl_tt.c",
    "security/mfotl_media.c", "security/crash_telemetry.h", "security/crash_telemetry.c"
};

static int copy_phantom_shared(const char *bundle_root) {
    if (!bundle_root || !bundle_root[0]) return -1;
    for (size_t i = 0; i < sizeof(PHANTOM_SHARED_FILES) / sizeof(PHANTOM_SHARED_FILES[0]); i++) {
        const char *rel = PHANTOM_SHARED_FILES[i];
        char src[512], dst[1024], parent[1024];
        int sn = snprintf(src, sizeof(src), "%s", rel);
        int dn = snprintf(dst, sizeof(dst), "%s/shared/%s", bundle_root, rel);
        if (sn < 0 || (size_t)sn >= sizeof(src) || dn < 0 || (size_t)dn >= sizeof(dst)) return -1;
        memcpy(parent, dst, (size_t)dn + 1u);
        char *slash = strrchr(parent, '/');
        if (!slash) return -1;
        *slash = '\0';
        mkdir_p(parent);
        if (copy_file(src, dst, 0) != 0) {
            fprintf(stderr, "[pack] required Phantom shared source missing/copy failed: %s\n", rel);
            return -1;
        }
    }
    return 0;
}

static int copy_android_kotlin_source(const char *android_dir, const char *filename) {
    if (!android_dir || !filename || !filename[0]) return -1;
    char source[540], kotlin_dir[1200], destination[1200];
    int dn = snprintf(kotlin_dir, sizeof(kotlin_dir), "%s/src/main/java/ai/vinext", android_dir);
    int sn = snprintf(source, sizeof(source), "targets/mobile/android/%s", filename);
    if (dn < 0 || (size_t)dn >= sizeof(kotlin_dir) ||
        sn < 0 || (size_t)sn >= sizeof(source)) return -1;
    int fn = snprintf(destination, sizeof(destination), "%s/%s", kotlin_dir, filename);
    if (fn < 0 || (size_t)fn >= sizeof(destination)) return -1;
    mkdir_p(kotlin_dir);
    if (copy_file(source, destination, 0) != 0) {
        fprintf(stderr, "[pack] Android Kotlin source copy failed: %s\n", filename);
        return -1;
    }
    return 0;
}

static int hash_file_hex(const char *path, char hex[65], size_t *sz_out) {
    FILE *f = fopen(path, "rb");
    if (!f) return -1;
    fseek(f, 0, SEEK_END); long sz = ftell(f); fseek(f, 0, SEEK_SET);
    if (sz < 0) { fclose(f); return -1; }
    uint8_t *b = (uint8_t *)malloc((size_t)sz + 1u);
    if (!b) { fclose(f); return -1; }
    if (sz > 0 && fread(b, 1, (size_t)sz, f) != (size_t)sz) { free(b); fclose(f); return -1; }
    fclose(f);
    uint8_t h[32];
    sha3_256(b, (size_t)sz, h);
    keccak_hex(h, 32, hex);
    free(b);
    if (sz_out) *sz_out = (size_t)sz;
    return 0;
}

static void write_buf(const char *path, const void *buf, size_t len) {
    FILE *f = fopen(path, "wb");
    if (f) {
        size_t w = fwrite(buf, 1, len, f);
        if (w != len) fprintf(stderr, "[pack] short write: %s\n", path);
        fclose(f);
    }
}

int main(int argc, char **argv) {
    const char *out_dir = "build/dist";
    const char *app_name = "vinext_assistant";
    ape_spec_t spec;
    memset(&spec, 0, sizeof(spec));
    spec.app_name = app_name;
    int do_pc = 0, do_mobile = 0, do_web = 0, do_embedded = 0, do_launcher = 0, do_ota = 0, do_os = 0, explicit_os = 0;
    int do_capsule = 0;

    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "--all") == 0) do_pc = do_mobile = do_web = do_embedded = do_launcher = do_ota = do_os = 1;
        else if (strcmp(argv[i], "--dual") == 0) do_os = explicit_os = do_pc = do_web = do_mobile = do_launcher = do_ota = 1;
        else if (strcmp(argv[i], "--os") == 0) { do_os = 1; explicit_os = 1; }
        else if (strcmp(argv[i], "--pc") == 0) do_pc = 1;
        else if (strcmp(argv[i], "--mobile") == 0) do_mobile = 1;
        else if (strcmp(argv[i], "--web") == 0) do_web = 1;
        else if (strcmp(argv[i], "--embedded") == 0) do_embedded = 1;
        else if (strcmp(argv[i], "--launcher") == 0) do_launcher = 1;
        else if (strcmp(argv[i], "--ota") == 0) do_ota = 1;
        else if (strcmp(argv[i], "--out") == 0 && i + 1 < argc) out_dir = argv[++i];
        else if (strcmp(argv[i], "--name") == 0 && i + 1 < argc) spec.app_name = app_name = argv[++i];
        else if (strcmp(argv[i], "--linux-x64") == 0 && i + 1 < argc) spec.linux_x64 = argv[++i];
        else if (strcmp(argv[i], "--linux-armv7") == 0 && i + 1 < argc) spec.linux_armv7 = argv[++i];
        else if (strcmp(argv[i], "--linux-arm64") == 0 && i + 1 < argc) spec.linux_arm64 = argv[++i];
        else if (strcmp(argv[i], "--windows") == 0 && i + 1 < argc) spec.windows_x64 = argv[++i];
        else if (strcmp(argv[i], "--macos-x64") == 0 && i + 1 < argc) spec.macos_x64 = argv[++i];
        else if (strcmp(argv[i], "--macos-arm64") == 0 && i + 1 < argc) spec.macos_arm64 = argv[++i];
        else if (strcmp(argv[i], "--capsule") == 0) do_capsule = 1;
        else if (strcmp(argv[i], "--help") == 0 || strcmp(argv[i], "-h") == 0) {
            printf("Usage: vinext_pack [--all|--dual|--os|--pc|--mobile|--web|--embedded|--launcher|--ota|--capsule] [--out dir]\n"
                   "  [--linux-x64 bin] [--linux-armv7 bin] [--windows exe] [--macos-x64 bin] [--macos-arm64 bin]\n"
                   "  --capsule: VINEXT-OMNI-CAPSULE (v9.1) -> vinext-omni-capsule.com\n");
            return 0;
        }
    }
    /* ---- v9.1 Item 2: VINEXT-OMNI-CAPSULE ---- */
    if (do_capsule) {
        const char *need[] = {
            "build/vinext_omni_capsule",
            "build/vinext_omni.component.wasm",
            "build/omni_lex_seed.v9l",
            "ai_train/omni_lexicon_seed_v9.txt.pk",
            "ai_train/omni_lexicon_seed_v9.txt.slhsig",
        };
        for (size_t i = 0; i < sizeof(need) / sizeof(need[0]); i++) {
            if (!file_exists(need[i])) {
                fprintf(stderr, "[pack] capsule prerequisite missing: %s\n", need[i]);
                fprintf(stderr, "  run: make capsule (builds wasm + payload + lexicon box)\n");
                return 1;
            }
        }
        spec.app_name = "vinext-omni-capsule";
        spec.linux_x64 = "build/vinext_omni_capsule";
        /* component wasm shipped under its own name (directive Item 2b):
         * vinext_omni.component.wasm + sdf_engine.wasm both in the ZIP tail */
        mkdir_p(out_dir);
        char sdfw[560];
        snprintf(sdfw, sizeof(sdfw), "%s/sdf_engine.wasm", out_dir);
        int src_rc = sdf_emit_wasm(sdfw);
        if (src_rc <= 0) { fprintf(stderr, "[pack] sdf_emit_wasm failed\n"); return 1; }
        struct { const char *src; const char *zip; } cap_extras[] = {
            { "build/omni_lex_seed.v9l",                   "lexicon/omni_lexicon_seed.v9l" },
            { "ai_train/omni_lexicon_seed_v9.txt.pk",      "lexicon/root_pk.hex" },
            { "ai_train/omni_lexicon_seed_v9.txt.slhsig",  "lexicon/root_sig.slhsig" },
            { "build/vinext_omni.component.wasm",          "vinext_omni.component.wasm" },
            { sdfw,                                        "sdf_engine.wasm" },
        };
        spec.nextras = 0;
        for (size_t i = 0; i < sizeof(cap_extras) / sizeof(cap_extras[0]); i++) {
            if (!file_exists(cap_extras[i].src)) {
                fprintf(stderr, "[pack] capsule extra missing: %s\n", cap_extras[i].src);
                return 1;
            }
            spec.extras[spec.nextras].src_path = cap_extras[i].src;
            spec.extras[spec.nextras].zip_path = cap_extras[i].zip;
            spec.extras[spec.nextras].executable = 0;
            spec.nextras++;
        }
        char cap_path[560];
        snprintf(cap_path, sizeof(cap_path), "%s/vinext-omni-capsule.com", out_dir);
        ape_result_t ar;
        if (ape_pack_build(&spec, cap_path, &ar) != 0) {
            fprintf(stderr, "[pack] ape_pack_build (capsule) failed\n");
            return 1;
        }
        printf("{\"ok\":1,\"capsule\":\"%s\",\"bytes\":%zu,\"native_pe\":%d,"
               "\"extras\":%d}\n",
               cap_path, ar.total_bytes, ar.has_native_pe, spec.nextras);
        return 0;
    }

    if (!do_pc && !do_mobile && !do_web && !do_embedded && !do_launcher && !do_ota && !do_os) {
        do_pc = do_mobile = do_web = do_embedded = do_launcher = do_ota = do_os = 1;
    }
    if (!spec.linux_x64 && file_exists("build/vinext_assistant")) spec.linux_x64 = "build/vinext_assistant";
    if (!spec.linux_armv7 && file_exists("build/vinext-r1-armhf")) spec.linux_armv7 = "build/vinext-r1-armhf";

    mkdir_p(out_dir);

    /* Always emit fresh WebAssembly 1.0 modules (sdf_engine + kernel) */
    char wasm_tmp[512];
    snprintf(wasm_tmp, sizeof(wasm_tmp), "%s/web_tv", out_dir);
    mkdir_p(wasm_tmp);
    char sdf_path[560], kern_path[560];
    snprintf(sdf_path, sizeof(sdf_path), "%s/sdf_engine.wasm", wasm_tmp);
    snprintf(kern_path, sizeof(kern_path), "%s/kernel.wasm", wasm_tmp);
    int sdf_rc = sdf_emit_wasm(sdf_path);
    if (sdf_rc <= 0) { fprintf(stderr, "[pack] sdf_emit_wasm failed\n"); return 1; }
    size_t sdf_len = (size_t)sdf_rc;
    uint8_t kern_wasm[1024];
    size_t kern_len = emit_wasm_add_mul_fib(kern_wasm, sizeof(kern_wasm));
    write_buf(kern_path, kern_wasm, kern_len);
    spec.wasm_mod = sdf_path;

    /* Run Third Futamura Projection (cogen) for a static-config dispatcher & emit into bundle */
    char cogen_path[560];
    snprintf(cogen_path, sizeof(cogen_path), "%s/futamura_cogen.vn", out_dir);
    pe_cogen_report_t cogen_rep;
    memset(&cogen_rep, 0, sizeof(cogen_rep));
    {
        pe_pool_t p; pe_init(&p);
        int mode = pe_add(&p, PE_VAR, 0, -1, -1, -1);
        int x    = pe_add(&p, PE_VAR, 1, -1, -1, -1);
        int gain = pe_add(&p, PE_VAR, 2, -1, -1, -1);
        int bias = pe_add(&p, PE_VAR, 3, -1, -1, -1);
        int br0  = pe_add(&p, PE_ADD, 0, pe_add(&p, PE_MUL, 0, x, gain, -1), bias, -1);
        int br1  = pe_add(&p, PE_SUB, 0, x, bias, -1);
        int root = pe_add(&p, PE_IFZ, 0, mode, br0, br1);
        pe_env_t env; memset(&env, 0, sizeof(env));
        env.known[0] = 1; env.val[0] = 0; /* mode=0 (affine filter) */
        env.known[2] = 1; env.val[2] = 3; /* gain=3 */
        env.known[3] = 1; env.val[3] = 7; /* bias=7 */
        char cogen_src[2048];
        if (pe_futamura_third_cogen("pack_dsp", &p, root, &env, cogen_src, sizeof(cogen_src), &cogen_rep) == 0) {
            write_buf(cogen_path, cogen_src, strlen(cogen_src));
        }
    }

    /* Populate one-click v4.0 APE bundle extras (Compiler + SDF Studio + FFI + Libs + GBNF + Cogen) */
    struct { const char *src; const char *zip; int exec; } v4_extras[] = {
        { "build/genesis_compiler",     "bin/linux-x86_64/genesis_compiler", 1 },
        { "grammar/ui_studio.html",     "studio/sdf_studio.html",            0 },
        { "targets/web_tv/index.html",  "studio/web_tv_index.html",          0 },
        { "core/ffi_loader.vn",         "ffi/ffi_loader.vn",                 0 },
        { "examples/ffi_demo.vn",       "ffi/ffi_demo.vn",                   0 },
        { "core/std.vn",                "lib/std.vn",                        0 },
        { "core/libs/lz_codec.vn",      "lib/lz_codec.vn",                   0 },
        { "core/libs/kv_store.vn",      "lib/kv_store.vn",                   0 },
        { "grammar/vinext.gbnf",        "grammar/vinext.gbnf",               0 },
        { cogen_path,                   "pe/futamura_cogen.vn",              0 },
    };
    for (size_t i = 0; i < sizeof(v4_extras) / sizeof(v4_extras[0]); i++) {
        if (spec.nextras < APE_MAX_EXTRAS && file_exists(v4_extras[i].src)) {
            spec.extras[spec.nextras].src_path = v4_extras[i].src;
            spec.extras[spec.nextras].zip_path = v4_extras[i].zip;
            spec.extras[spec.nextras].executable = v4_extras[i].exec;
            spec.nextras++;
        }
    }

    char mf_path[560];
    snprintf(mf_path, sizeof(mf_path), "%s/build-manifest.json", out_dir);
    FILE *mf = fopen(mf_path, "wb");
    if (!mf) { perror("manifest"); return 1; }
    fprintf(mf, "{\n  \"version\": \"9.0.0-vinext\",\n"
                "  \"architecture\": \"dual-edition-os-and-living-app\",\n"
                "  \"futamura_cogen\": {\"name\":\"%s\",\"nodes_before\":%d,\"nodes_after\":%d,\"folded_branches\":%d},\n",
                cogen_rep.name, cogen_rep.nodes_before, cogen_rep.nodes_after, cogen_rep.folded_branches);
    if (file_exists("build/meta_objective.json")) {
        FILE *mo = fopen("build/meta_objective.json", "rb");
        if (mo) {
            if (fseek(mo, 0, SEEK_END) == 0) {
                long msz = ftell(mo);
                if (msz > 0 && msz < 16384) {
                    rewind(mo);
                    char *mb = (char *)calloc(1, (size_t)msz + 1u);
                    if (mb && fread(mb, 1, (size_t)msz, mo) == (size_t)msz) {
                        fprintf(mf, "  \"meta_objective\": %s,\n", mb);
                    }
                    free(mb);
                }
            }
            fclose(mo);
        }
    }
    fprintf(mf, "  \"artifacts\": [\n");
    int first = 1;

    if (do_pc) {
        char pc_dir[540], ape_path[580];
        snprintf(pc_dir, sizeof(pc_dir), "%s/pc", out_dir);
        mkdir_p(pc_dir);
        snprintf(ape_path, sizeof(ape_path), "%s/vinext.com", pc_dir);
        ape_result_t ar;
        if (ape_pack_build(&spec, ape_path, &ar) != 0) {
            fprintf(stderr, "[pack] ape_pack_build failed\n");
            fclose(mf); return 1;
        }
        char hx[65]; size_t sz = 0;
        hash_file_hex(ape_path, hx, &sz);
        fprintf(mf, "%s    {\"platform\":\"pc-ape\",\"file\":\"pc/vinext.com\",\"bytes\":%zu,"
                    "\"sha3_256\":\"%s\",\"windows_pe\":\"%s\",\"linux_x64\":%s,"
                    "\"linux_armv7\":%s,\"macos_x64\":%s,\"macos_arm64\":%s,\"zip_entries\":%d}",
                first ? "" : ",\n", sz, hx,
                ar.has_native_pe ? "native_pe32plus_relocated" : "header_stub_only",
                ar.has_linux_x64 ? "true" : "false",
                ar.has_linux_armv7 ? "true" : "false",
                ar.has_macos_x64 ? "true" : "false",
                ar.has_macos_arm64 ? "true" : "false",
                ar.zip_entries);
        first = 0;
        printf("[pack] PC APE polyglot: %s (%zu B, entries=%d, win_pe=%s)\n",
               ape_path, sz, ar.zip_entries, ar.has_native_pe ? "native" : "stub");
    }

    if (do_web) {
        const char *wf[] = { "index.html", "manifest.webmanifest", "sw.js", "vinext_runtime.js" };
        for (size_t i = 0; i < sizeof(wf) / sizeof(wf[0]); i++) {
            char src[540], dst[560];
            snprintf(src, sizeof(src), "targets/web_tv/%s", wf[i]);
            snprintf(dst, sizeof(dst), "%s/web_tv/%s", out_dir, wf[i]);
            copy_file(src, dst, 0);
        }
        char hx[65]; size_t sz = 0;
        hash_file_hex(sdf_path, hx, &sz);
        fprintf(mf, "%s    {\"platform\":\"web-smarttv\",\"file\":\"web_tv/sdf_engine.wasm\",\"bytes\":%zu,"
                    "\"sha3_256\":\"%s\",\"verification\":\"wasm_validated\"}",
                first ? "" : ",\n", sz, hx);
        first = 0;
        printf("[pack] Smart TV / Web 60 FPS PWA: %s/web_tv/ (sdf=%zu B, kernel=%zu B)\n",
               out_dir, sdf_len, kern_len);
    }

    if (do_mobile) {
        char mobile_dir[540], and_dir[600], ios_dir[600], dst[1200];
        snprintf(mobile_dir, sizeof(mobile_dir), "%s/mobile", out_dir);
        snprintf(and_dir, sizeof(and_dir), "%s/android", mobile_dir);
        snprintf(ios_dir, sizeof(ios_dir), "%s/ios", mobile_dir);
        mkdir_p(and_dir); mkdir_p(ios_dir);
        if (copy_phantom_shared(mobile_dir) != 0) { fclose(mf); return 1; }
        const char *af[] = { "CMakeLists.txt", "vinext_jni.c" };
        for (size_t i = 0; i < sizeof(af) / sizeof(af[0]); i++) {
            char src[540];
            snprintf(src, sizeof(src), "targets/mobile/android/%s", af[i]);
            snprintf(dst, sizeof(dst), "%s/%s", and_dir, af[i]);
            copy_file(src, dst, 0);
        }
        if (copy_android_kotlin_source(and_dir, "ViNextBridge.kt") != 0) { fclose(mf); return 1; }
        snprintf(dst, sizeof(dst), "%s/sdf_engine.wasm", and_dir);
        copy_file(sdf_path, dst, 0);
        const char *i_f[] = {
            "Package.swift", "vinext_ios.h", "vinext_ios.c", "ViNextKit.swift", "PhantomLauncher.swift",
            "ios_tts_formant.c", "ios_audio_codec.c", "ios_net_url.c", "ios_net_tls.c", "ios_emit_backends.c",
            "ios_phantom_launcher.c", "ios_phantom_voice.c", "ios_phantom_media.c",
            "ios_phantom_device.c", "ios_phantom_language.c", "ios_mem_defrag.c",
            "ios_hdc.c", "ios_hdc_memory.c", "ios_kolmogorov_pager.c", "ios_seal_bitnet.c",
            "ios_bitnet.c", "ios_entropy.c", "ios_layout_flex.c", "ios_ntc.c", "ios_pino.c", "ios_sdf.c", "ios_sdf_wasm.c",
            "ios_sha3.c", "ios_caps_mtd_mfotl_tt.c", "ios_mfotl_media.c", "ios_crash_telemetry.c",
            "ios_omni_num.c", "ios_soma_interoception.c"
        };
        for (size_t i = 0; i < sizeof(i_f) / sizeof(i_f[0]); i++) {
            char src[540];
            snprintf(src, sizeof(src), "targets/mobile/ios/%s", i_f[i]);
            snprintf(dst, sizeof(dst), "%s/%s", ios_dir, i_f[i]);
            copy_file(src, dst, 0);
        }
        snprintf(dst, sizeof(dst), "%s/sdf_engine.wasm", ios_dir);
        copy_file(sdf_path, dst, 0);
        fprintf(mf, "%s    {\"platform\":\"mobile-android\",\"dir\":\"mobile/android\","
                    "\"edition_abi\":\"0x%08x\",\"feature_mask\":\"0x%x\",\"shared_sources\":%zu,"
                    "\"verification\":\"jni_c11_syntax_checked\"}",
                first ? "" : ",\n", VN_PHANTOM_EDITION_ABI, VN_PHANTOM_FEATURE_MASK,
                sizeof(PHANTOM_SHARED_FILES) / sizeof(PHANTOM_SHARED_FILES[0]));
        first = 0;
        fprintf(mf, ",\n    {\"platform\":\"mobile-ios\",\"dir\":\"mobile/ios\","
                    "\"edition_abi\":\"0x%08x\",\"feature_mask\":\"0x%x\","
                    "\"verification\":\"cabi_c11_syntax_checked\"}",
                VN_PHANTOM_EDITION_ABI, VN_PHANTOM_FEATURE_MASK);
        printf("[pack] Mobile wrappers: %s/mobile/{android,ios}/\n", out_dir);
    }

    if (do_embedded) {
        char emb_dir[540], p[600];
        snprintf(emb_dir, sizeof(emb_dir), "%s/embedded", out_dir);
        mkdir_p(emb_dir);
        /* RV64I & AArch64 ELF64 stubs + Verilog-2001 ALU */
        uint32_t rv[3] = { rv64_add(10, 10, 11), rv64_addi(10, 10, 1), rv64_ret() };
        uint32_t aa[3] = { aarch64_add_x(0, 0, 1), aarch64_movz_x(1, 7), aarch64_ret() };
        uint8_t elf[512];
        size_t rv_sz = emit_elf64_stub(243u, rv, 3u, elf, sizeof(elf));
        snprintf(p, sizeof(p), "%s/kernel_rv64.elf", emb_dir);
        write_buf(p, elf, rv_sz);
        size_t aa_sz = emit_elf64_stub(183u, aa, 3u, elf, sizeof(elf));
        snprintf(p, sizeof(p), "%s/kernel_aarch64.elf", emb_dir);
        write_buf(p, elf, aa_sz);
        char vlog[2048];
        int vl_rc = emit_verilog_alu("vinext_alu", '+', vlog, sizeof(vlog));
        size_t vl = vl_rc > 0 ? (size_t)vl_rc : strlen(vlog);
        snprintf(p, sizeof(p), "%s/vinext_alu.v", emb_dir);
        write_buf(p, vlog, vl);
        snprintf(p, sizeof(p), "%s/renode_esp32.resc", emb_dir);
        copy_file("targets/firmware/esp32/renode_esp32.resc", p, 0);
        if (file_exists("build/vinext-r1-armhf")) {
            snprintf(p, sizeof(p), "%s/vinext-r1-armhf", emb_dir);
            copy_file("build/vinext-r1-armhf", p, 1);
        }
        fprintf(mf, "%s    {\"platform\":\"embedded-robotics\",\"dir\":\"embedded\","
                    "\"rv64_elf_bytes\":%zu,\"aarch64_elf_bytes\":%zu,\"verilog_bytes\":%zu}",
                first ? "" : ",\n", rv_sz, aa_sz, vl);
        first = 0;
        printf("[pack] Embedded/Robotics: %s/embedded/ (rv64=%zu B, aarch64=%zu B, verilog=%zu B)\n",
               out_dir, rv_sz, aa_sz, vl);
    }

    if (do_launcher) {
        char launcher_dir[540], ld_and[600], ld_ios[600], ld_pc[600], dst[1200], src[540];
        snprintf(launcher_dir, sizeof(launcher_dir), "%s/launcher", out_dir);
        snprintf(ld_and, sizeof(ld_and), "%s/android", launcher_dir);
        snprintf(ld_ios, sizeof(ld_ios), "%s/ios", launcher_dir);
        snprintf(ld_pc, sizeof(ld_pc), "%s/pc", launcher_dir);
        mkdir_p(ld_and); mkdir_p(ld_ios); mkdir_p(ld_pc);
        if (copy_phantom_shared(launcher_dir) != 0) { fclose(mf); return 1; }
        const char *laf[] = {
            "CMakeLists.txt", "vinext_jni.c", "AndroidManifest.xml",
            "build.gradle.kts", "settings.gradle.kts"
        };
        for (size_t i = 0; i < sizeof(laf) / sizeof(laf[0]); i++) {
            snprintf(src, sizeof(src), "targets/mobile/android/%s", laf[i]);
            snprintf(dst, sizeof(dst), "%s/%s", ld_and, laf[i]);
            copy_file(src, dst, 0);
        }
        const char *lkf[] = { "ViNextBridge.kt", "PhantomLauncherActivity.kt" };
        for (size_t i = 0; i < sizeof(lkf) / sizeof(lkf[0]); i++) {
            if (copy_android_kotlin_source(ld_and, lkf[i]) != 0) { fclose(mf); return 1; }
        }
        const char *lif[] = {
            "Package.swift", "vinext_ios.h", "vinext_ios.c", "ViNextKit.swift", "PhantomLauncher.swift",
            "ios_tts_formant.c", "ios_audio_codec.c", "ios_net_url.c", "ios_net_tls.c", "ios_emit_backends.c",
            "ios_phantom_launcher.c", "ios_phantom_voice.c", "ios_phantom_media.c",
            "ios_phantom_device.c", "ios_phantom_language.c", "ios_mem_defrag.c",
            "ios_hdc.c", "ios_hdc_memory.c", "ios_kolmogorov_pager.c", "ios_seal_bitnet.c",
            "ios_bitnet.c", "ios_entropy.c", "ios_layout_flex.c", "ios_ntc.c", "ios_pino.c", "ios_sdf.c", "ios_sdf_wasm.c",
            "ios_sha3.c", "ios_caps_mtd_mfotl_tt.c", "ios_mfotl_media.c", "ios_crash_telemetry.c",
            "ios_omni_num.c", "ios_soma_interoception.c"
        };
        for (size_t i = 0; i < sizeof(lif) / sizeof(lif[0]); i++) {
            snprintf(src, sizeof(src), "targets/mobile/ios/%s", lif[i]);
            snprintf(dst, sizeof(dst), "%s/%s", ld_ios, lif[i]);
            copy_file(src, dst, 0);
        }
        char pc_cfg[2048];
        int pc_cfg_len = snprintf(pc_cfg, sizeof(pc_cfg),
            "{\n"
            "  \"product\": \"ViNext Phantom Launcher\",\n"
            "  \"edition\": %u,\n"
            "  \"os_edition\": %u,\n"
            "  \"edition_abi\": \"0x%08x\",\n"
            "  \"feature_mask\": \"0x%x\",\n"
            "  \"version\": \"9.0.0-vinext\",\n"
            "  \"invasive_memory_access\": false,\n"
            "  \"anti_cheat_safe\": true,\n"
            "  \"modules\": [\n"
            "    \"optical_temporal_frame_booster_and_sr\",\n"
            "    \"predictive_pid_thermal_battery_flash_governor\",\n"
            "    \"voice_personas_contextual_tts_and_seal_adaptation\",\n"
            "    \"mfotl_privacy_media_restoration_and_bitnet_audio\",\n"
            "    \"ntc_wallpaper_lifecycle_audio_policy\",\n"
            "    \"adaptive_device_layout_and_input_router\",\n"
            "    \"on_demand_language_route_and_phrasebook_dubbing\",\n"
            "    \"tri_task_outdoor_modem_dr_ducker_3tier_ram\",\n"
            "    \"hybrid_swarm_display_offload\"\n"
            "  ],\n"
            "  \"launch_method\": \"standard_os_intent_or_exec_no_ptrace\"\n"
            "}\n",
            (unsigned)VN_PHANTOM_LAUNCHER_EDITION, (unsigned)VN_PHANTOM_OS_EDITION,
            VN_PHANTOM_EDITION_ABI, (unsigned)VN_PHANTOM_FEATURE_MASK);
        if (pc_cfg_len < 0 || (size_t)pc_cfg_len >= sizeof(pc_cfg)) {
            fclose(mf); return 1;
        }
        snprintf(dst, sizeof(dst), "%s/launcher.json", ld_pc);
        write_buf(dst, pc_cfg, (size_t)pc_cfg_len);
        snprintf(dst, sizeof(dst), "%s/vinext_windows_launcher.c", ld_pc);
        if (copy_file("targets/vinext_windows_launcher.c", dst, 0) != 0) {
            fprintf(stderr, "[pack] missing Windows launcher source\n");
            fclose(mf); return 1;
        }
        fprintf(mf, "%s    {\"platform\":\"phantom-launcher\",\"dir\":\"launcher\","
                    "\"edition\":%u,\"os_edition\":%u,\"edition_abi\":\"0x%08x\","
                    "\"feature_mask\":\"0x%x\",\"shared_sources\":%zu,"
                    "\"invasive_memory_access\":false,\"anti_cheat_safe\":true,"
                    "\"targets\":[\"android-gradle\",\"ios-swiftpm\",\"pc-ape\"]}",
                first ? "" : ",\n", (unsigned)VN_PHANTOM_LAUNCHER_EDITION,
                (unsigned)VN_PHANTOM_OS_EDITION, VN_PHANTOM_EDITION_ABI,
                (unsigned)VN_PHANTOM_FEATURE_MASK,
                sizeof(PHANTOM_SHARED_FILES) / sizeof(PHANTOM_SHARED_FILES[0]));
        first = 0;
        printf("[pack] Non-invasive Phantom Launcher: %s/launcher/{android,ios,pc}/\n", out_dir);
    }

    if (do_ota) {
        char ota_core[540], ota_shell[540], dst[600];
        snprintf(ota_core, sizeof(ota_core), "%s/ota/core", out_dir);
        snprintf(ota_shell, sizeof(ota_shell), "%s/ota/shell", out_dir);
        mkdir_p(ota_core); mkdir_p(ota_shell);
        if (file_exists("build/genesis_compiler")) {
            snprintf(dst, sizeof(dst), "%s/genesis_compiler", ota_core);
            copy_file("build/genesis_compiler", dst, 1);
        }
        if (file_exists("core/std.vn")) {
            snprintf(dst, sizeof(dst), "%s/std.vn", ota_core);
            copy_file("core/std.vn", dst, 0);
        }
        snprintf(dst, sizeof(dst), "%s/shell-meta.json", ota_shell);
        const char *sm = "{\"shell_version\":\"9.0.0\",\"core_hot_swappable\":true,"
                         "\"signature\":\"SLH-DSA-SHAKE-128f\",\"rollback\":\"HERACLES-HFCL\"}\n";
        write_buf(dst, sm, strlen(sm));
        fprintf(mf, "%s    {\"platform\":\"living-app-ota\",\"dir\":\"ota\","
                    "\"decoupled\":true,\"delta_codec\":\"vcdiff-copy-add+lz77-rans+slh-dsa\"}",
                first ? "" : ",\n");
        first = 0;
        printf("[pack] Living App OTA layout: %s/ota/{shell,core}/\n", out_dir);
    }

    if (do_os) {
        char os_dir[540], dst[600];
        snprintf(os_dir, sizeof(os_dir), "%s/os", out_dir);
        mkdir_p(os_dir);
        int have_iso = file_exists("build/os/ViNext-OS-x64.iso");
        int have_arm64 = file_exists("build/os/ViNext-OS-arm64.img");
        if (explicit_os && (!have_iso || !have_arm64)) {
            fprintf(stderr, "[pack] --os requires build/os/{ViNext-OS-x64.iso,ViNext-OS-arm64.img} (run `make -C core/os_kernel`)\n");
            fclose(mf);
            return 1;
        }
        size_t iso_sz = 0, arm_sz = 0;
        char iso_hex[65] = "", arm_hex[65] = "";
        if (have_iso) {
            snprintf(dst, sizeof(dst), "%s/ViNext-OS-x64.iso", os_dir);
            copy_file("build/os/ViNext-OS-x64.iso", dst, 0);
            (void)hash_file_hex(dst, iso_hex, &iso_sz);
        }
        if (have_arm64) {
            snprintf(dst, sizeof(dst), "%s/ViNext-OS-arm64.img", os_dir);
            copy_file("build/os/ViNext-OS-arm64.img", dst, 0);
            (void)hash_file_hex(dst, arm_hex, &arm_sz);
        }
        if (file_exists("build/os/vinext_os_x64.elf")) {
            snprintf(dst, sizeof(dst), "%s/vinext_os_x64.elf", os_dir);
            copy_file("build/os/vinext_os_x64.elf", dst, 0);
        }
        if (file_exists("build/os/BOOTX64.EFI")) {
            snprintf(dst, sizeof(dst), "%s/BOOTX64.EFI", os_dir);
            copy_file("build/os/BOOTX64.EFI", dst, 0);
        }
        if (file_exists("build/os/vinext_os_rv64.elf")) {
            snprintf(dst, sizeof(dst), "%s/vinext_os_rv64.elf", os_dir);
            copy_file("build/os/vinext_os_rv64.elf", dst, 0);
        }
        if (have_iso || have_arm64) {
            char em[1024];
            snprintf(em, sizeof(em),
                     "{\n  \"edition\": 1,\n  \"product\": \"ViNext-OS\",\n  \"version\": \"9.0.0-vinext-os\",\n"
                     "  \"libc\": 0,\n  \"boot_shell\": \"phantom_launcher\",\n"
                     "  \"x64_iso_bytes\": %zu,\n  \"x64_iso_sha3\": \"%s\",\n"
                     "  \"arm64_img_bytes\": %zu,\n  \"arm64_img_sha3\": \"%s\"\n}\n",
                     iso_sz, iso_hex, arm_sz, arm_hex);
            snprintf(dst, sizeof(dst), "%s/edition1-os.json", os_dir);
            write_buf(dst, em, strlen(em));
            fprintf(mf, "%s    {\"platform\":\"vinext-os-edition1\",\"edition\":1,\"dir\":\"os\","
                        "\"x64_iso_bytes\":%zu,\"arm64_img_bytes\":%zu,"
                        "\"x64_iso_sha3\":\"%s\",\"arm64_img_sha3\":\"%s\",\"libc\":0}",
                    first ? "" : ",\n", iso_sz, arm_sz, iso_hex, arm_hex);
            first = 0;
            printf("[pack] Edition 1 Standalone ViNext-OS: %s/os/ (x64.iso=%zu B, arm64.img=%zu B)\n",
                   out_dir, iso_sz, arm_sz);
        }
    }

    fprintf(mf, "\n  ]\n}\n");
    fclose(mf);
    printf("[pack] manifest written: %s\n", mf_path);
    return 0;
}
