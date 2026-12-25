/* Minimal standard JNI ABI header stub for strict C11 syntax-checking without Android NDK */
#ifndef VINEXT_TEST_JNI_H
#define VINEXT_TEST_JNI_H
#include <stddef.h>
#include <stdint.h>
#define JNIEXPORT
#define JNICALL
typedef uint8_t  jboolean;
typedef int8_t   jbyte;
typedef int16_t  jshort;
typedef int32_t  jint;
typedef int32_t  jsize;
typedef int64_t  jlong;
typedef double   jdouble;
typedef float    jfloat;
typedef void    *jobject;
typedef jobject  jclass;
typedef jobject  jstring;
typedef jobject  jarray;
typedef jobject  jshortArray;
typedef jobject  jbyteArray;
typedef jobject  jintArray;
struct JNINativeInterface_;
typedef const struct JNINativeInterface_ *JNIEnv;
struct JNINativeInterface_ {
    jstring     (*NewStringUTF)(JNIEnv *, const char *);
    const char *(*GetStringUTFChars)(JNIEnv *, jstring, jboolean *);
    void        (*ReleaseStringUTFChars)(JNIEnv *, jstring, const char *);
    jshortArray (*NewShortArray)(JNIEnv *, jsize);
    void        (*SetShortArrayRegion)(JNIEnv *, jshortArray, jsize, jsize, const jshort *);
    void        (*GetShortArrayRegion)(JNIEnv *, jshortArray, jsize, jsize, jshort *);
    jbyteArray  (*NewByteArray)(JNIEnv *, jsize);
    void        (*GetByteArrayRegion)(JNIEnv *, jbyteArray, jsize, jsize, jbyte *);
    void        (*SetByteArrayRegion)(JNIEnv *, jbyteArray, jsize, jsize, const jbyte *);
    jintArray   (*NewIntArray)(JNIEnv *, jsize);
    void        (*SetIntArrayRegion)(JNIEnv *, jintArray, jsize, jsize, const jint *);
    jsize       (*GetArrayLength)(JNIEnv *, jarray);
    jboolean    (*ExceptionCheck)(JNIEnv *);
};
#endif
