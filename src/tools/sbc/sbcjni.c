/* JNI 桥：把开源的 SBC 解码器（Open Interface codec, Apache-2.0）暴露给 Java 侧 */
#include <jni.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include "oi_codec_sbc.h"

#define PCM_CAP 16384

typedef struct {
    OI_CODEC_SBC_DECODER_CONTEXT ctx;
    OI_UINT32 data[1024];
    OI_INT16 pcm[PCM_CAP / 2];
} Dec;

JNIEXPORT jlong JNICALL
Java_com_lm_btsink_SbcCodec_nInit(JNIEnv *e, jclass c, jint maxCh) {
    Dec *d = (Dec *) calloc(1, sizeof(Dec));
    if (!d) return 0;
    OI_STATUS s = OI_CODEC_SBC_DecoderReset(&d->ctx, d->data, sizeof(d->data),
                                            (OI_UINT8) maxCh, (OI_UINT8) maxCh,
                                            FALSE, FALSE);
    if (s != OI_OK) { free(d); return 0; }
    return (jlong) (intptr_t) d;
}

JNIEXPORT jint JNICALL
Java_com_lm_btsink_SbcCodec_nDecode(JNIEnv *e, jclass c, jlong h,
                                    jbyteArray in, jint off, jint len, jshortArray out) {
    Dec *d = (Dec *) (intptr_t) h;
    if (!d) return -1;
    jbyte *ib = (*e)->GetByteArrayElements(e, in, NULL);
    const OI_BYTE *p = (const OI_BYTE *) ib + off;
    OI_UINT32 fb = (OI_UINT32) len;
    OI_UINT32 fbIn = fb;
    OI_UINT32 pb = sizeof(d->pcm);
    OI_STATUS s = OI_CODEC_SBC_DecodeFrame(&d->ctx, &p, &fb, d->pcm, &pb);
    int n = 0;
    if (s == OI_OK && pb > 0) {
        n = (int) (pb / 2);
        (*e)->SetShortArrayRegion(e, out, 0, n, d->pcm);
    }
    (*e)->ReleaseByteArrayElements(e, in, ib, JNI_ABORT);
    int used = (int) (fbIn - fb);
    if (s != OI_OK) return -(int) s;
    if (used > 0xffff) used = 0xffff;
    return ((used & 0xffff) << 16) | (n & 0xffff);
}

JNIEXPORT jint JNICALL
Java_com_lm_btsink_SbcCodec_nRate(JNIEnv *e, jclass c, jlong h) {
    Dec *d = (Dec *) (intptr_t) h;
    return d ? (jint) d->ctx.common.frameInfo.frequency : 0;
}

JNIEXPORT jint JNICALL
Java_com_lm_btsink_SbcCodec_nChannels(JNIEnv *e, jclass c, jlong h) {
    Dec *d = (Dec *) (intptr_t) h;
    return d ? (jint) d->ctx.common.frameInfo.nrof_channels : 0;
}

JNIEXPORT jint JNICALL
Java_com_lm_btsink_SbcCodec_nFrames(JNIEnv *e, jclass c, jlong h) {
    Dec *d = (Dec *) (intptr_t) h;
    return d ? (jint) d->ctx.common.frameInfo.nrof_blocks : 0;
}

JNIEXPORT void JNICALL
Java_com_lm_btsink_SbcCodec_nFree(JNIEnv *e, jclass c, jlong h) {
    Dec *d = (Dec *) (intptr_t) h;
    if (d) free(d);
}

/* ---------- 串口（HCI UART）原生读写，保证 raw 模式 ---------- */
#include <fcntl.h>
#include <unistd.h>
#include <termios.h>
#include <errno.h>
#include <sys/ioctl.h>

JNIEXPORT jint JNICALL
Java_com_lm_btsink_NativeTty_nOpen(JNIEnv *e, jclass c, jstring path) {
    const char *p = (*e)->GetStringUTFChars(e, path, NULL);
    int fd = open(p, O_RDWR | O_NOCTTY | O_NONBLOCK);
    (*e)->ReleaseStringUTFChars(e, path, p);
    if (fd < 0) return -errno;
    /* UE6 适配：BCM4345C0 走 2 Mbps + 硬件流控（BOTHER 显式速率） */
    struct t2x { unsigned int c_iflag,c_oflag,c_cflag,c_lflag; unsigned char c_line,c_cc[19]; unsigned int c_ispeed,c_ospeed; };
#ifndef TCGETS2
#define TCGETS2 _IOR('T',0x2A,struct t2x)
#endif
#ifndef TCSETS2
#define TCSETS2 _IOW('T',0x2B,struct t2x)
#endif
    struct t2x t2;
    memset(&t2, 0, sizeof(t2));
    if (ioctl(fd, TCGETS2, &t2) == 0) {
        t2.c_iflag = 0; t2.c_oflag = 0; t2.c_lflag = 0;
        t2.c_cflag &= ~(CSIZE|CSTOPB|PARENB|PARODD);
        t2.c_cflag |= (CS8|CREAD|CLOCAL|CRTSCTS);
        t2.c_cflag &= ~(0010017); t2.c_cflag |= 0010000; /* BOTHER */
        t2.c_ispeed = 2000000; t2.c_ospeed = 2000000;
        t2.c_cc[6] = 1; t2.c_cc[5] = 0;
        ioctl(fd, TCSETS2, &t2);
        tcflush(fd, TCIOFLUSH);
    }
    /* 去掉 NONBLOCK，读侧用 select 做超时 */
    int fl = fcntl(fd, F_GETFL, 0);
    fcntl(fd, F_SETFL, fl & ~O_NONBLOCK);
    return fd;
}

JNIEXPORT jint JNICALL
Java_com_lm_btsink_NativeTty_nRead(JNIEnv *e, jclass c, jint fd, jbyteArray buf, jint off, jint len) {
    jbyte *b = (*e)->GetByteArrayElements(e, buf, NULL);
    int n = (int) read(fd, b + off, len);
    int err = errno;
    (*e)->ReleaseByteArrayElements(e, buf, b, 0);
    return (n < 0) ? -err : n;
}

JNIEXPORT jint JNICALL
Java_com_lm_btsink_NativeTty_nReadByte(JNIEnv *e, jclass c, jint fd) {
    unsigned char b;
    int n = (int) read(fd, &b, 1);
    if (n == 1) return b;
    return (n < 0) ? -errno : -1000;
}

JNIEXPORT jint JNICALL
Java_com_lm_btsink_NativeTty_nWrite(JNIEnv *e, jclass c, jint fd, jbyteArray buf, jint off, jint len) {
    jbyte *b = (*e)->GetByteArrayElements(e, buf, NULL);
    int n = (int) write(fd, b + off, len);
    int err = errno;
    (*e)->ReleaseByteArrayElements(e, buf, b, JNI_ABORT);
    return (n < 0) ? -err : n;
}

JNIEXPORT void JNICALL
Java_com_lm_btsink_NativeTty_nClose(JNIEnv *e, jclass c, jint fd) {
    if (fd >= 0) close(fd);
}
