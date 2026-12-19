#include "mobile_stubs/jni.h"
#include "../security/artifact_verify.h"
#include "../security/hotpatch.h"
#include <assert.h>
#include <stdio.h>

JNIEXPORT jint JNICALL Java_ai_vinext_ViNextBridge_nativeVerifyArtifact(
    JNIEnv *, jclass, jbyteArray, jbyteArray, jbyteArray, jboolean);

typedef struct { uint8_t *p; jsize n; } bytes_t;
static jsize length(JNIEnv *env, jarray a) { (void)env; return ((const bytes_t *)a)->n; }
static void copy(JNIEnv *env, jbyteArray a, jsize off, jsize n, jbyte *out) {
    (void)env;
    const bytes_t *b = (const bytes_t *)a;
    assert(off >= 0 && n >= 0 && off <= b->n - n);
    memcpy(out, b->p + off, (size_t)n);
}
static jboolean no_exception(JNIEnv *env) { (void)env; return 0; }
static jint verify(bytes_t *a, bytes_t *s, bytes_t *k, jboolean ota) {
    static const struct JNINativeInterface_ v = {
        .GetArrayLength = length, .GetByteArrayRegion = copy, .ExceptionCheck = no_exception
    };
    JNIEnv env = &v;
    return Java_ai_vinext_ViNextBridge_nativeVerifyArtifact(&env, NULL,
        (jbyteArray)a, (jbyteArray)s, (jbyteArray)k, ota);
}
int main(void) {
    uint8_t seed[48] = {1}, source[] = "fn hello() { return 42; }";
    slh_pk_t pk;
    slh_sk_t sk;
    slh_keygen(seed, &pk, &sk);
    uint8_t envelope[VN_MODULE_SIGNATURE_BYTES], msg[64];
    slh_sig_t sig;
    vn_module_commit(source, sizeof(source) - 1u, msg);
    assert(slh_sign(&sk, NULL, msg, sizeof(msg), &sig) == 0);
    memcpy(envelope, "VNM1", 4);
    memcpy(envelope + 4, pk.raw, SLH_PK_BYTES);
    memcpy(envelope + 4 + SLH_PK_BYTES, sig.raw, SLH_SIG_BYTES);
    bytes_t artifact = {source, sizeof(source) - 1u}, signature = {envelope, sizeof(envelope)}, key = {pk.raw, SLH_PK_BYTES};
    assert(verify(&artifact, &signature, &key, 0) == 1);
    source[0] ^= 1;
    assert(verify(&artifact, &signature, &key, 0) == 0);
    source[0] ^= 1;
    pk.raw[0] ^= 1;
    assert(verify(&artifact, &signature, &key, 0) == 0);
    pk.raw[0] ^= 1;
    signature.n--;
    assert(verify(&artifact, &signature, &key, 0) == -1);
    uint8_t base[] = "base artifact", target[] = "base artifact updated!";
    uint8_t delta[VN_OTA_HEADER_BYTES + 1024];
    vn_delta_hdr_t hdr;
    assert(sizeof(hdr) == VN_OTA_HEADER_BYTES);
    size_t n = vn_delta_encode(base, sizeof(base), target, sizeof(target), delta + sizeof(hdr), 1024, &hdr);
    assert(n > 0 && vn_delta_sign(&hdr, &sk) == 0);
    memcpy(delta, &hdr, sizeof(hdr));
    artifact.p = delta;
    artifact.n = (jsize)(sizeof(hdr) + n);
    assert(verify(&artifact, NULL, &key, 1) == 1);
    delta[VN_OTA_HEADER_BYTES] ^= 1;
    assert(verify(&artifact, NULL, &key, 1) == 0);
    delta[VN_OTA_HEADER_BYTES] ^= 1;
    delta[20] ^= 1;
    assert(verify(&artifact, NULL, &key, 1) == 0);
    delta[20] ^= 1;
    artifact.n--;
    assert(verify(&artifact, NULL, &key, 1) == 0);
    puts("[android verifier] JNI valid module and OTA, wrong key, truncation, and tampering PASS");
    return 0;
}
