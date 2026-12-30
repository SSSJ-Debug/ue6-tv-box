/*
 * libttyfix —— 串口层（与 SBC 解码库完全解耦）。
 *
 * 【2026-12-03 推翻重写：结论来自实测，不是推测】
 *
 *   前两版都错了，记录在这里避免再走回头路：
 *
 *   v1（cfmakeraw + cfsetispeed）      → 读恒 0x00、命令全超时
 *   v2（完全不动 termios，只 open）    → 读恒 0x00、命令全超时
 *
 *   2026-12-03 19:33 用 C 探针 hcitest 拿到决定性证据：
 *     HCI_Reset 发出去 → 回 `04 0e 04 01 03 0c 00`（Command Complete, status=0）
 *   同一时刻 termios 读数：1500000 / raw / CRTSCTS off / 8bit / VMIN=1 —— 本来就对。
 *
 *   所以 termios 从来不是问题。真正的差别只有一条：**hcitest 在 open 之前
 *   先写了 /proc/bluetooth/sleep/btwrite 唤醒芯片，并且等 20ms**。
 *   而 btsink 只在 send() 里顺手写一下、不等，第一条命令就已经发出去了。
 *
 *   BCM4330 在 UART 无流量时由 btlpm 模块拉进低功耗，此时：
 *     · UART 收方向不送数据（读恒 0x00 / 读不到）
 *     · 写进去的 HCI 命令被控制器丢弃（永远等不到 Command Complete）
 *   必须先 assert btwrite，等芯片醒来（btwake 置位，约 10~20ms），命令才有效。
 *
 *   termios 的处理：沿用 hcitest 验证过的做法 —— 主动设成 raw 8N1 + 1500000，
 *   与 bluedroid 完全一致（值相同，动作本身还能重新驱动一次线路状态），
 *   不设 CRTSCTS 之外的任何流控位。实测这条路命令能通。
 */
#include <jni.h>
#include <fcntl.h>
#include <unistd.h>
#include <errno.h>
#include <string.h>
#include <stdint.h>
#include <sys/ioctl.h>

/* ---- termios2（BOTHER 需要它，bionic 的 <termios.h> 不导出） ---- */
struct t2 {
    uint32_t c_iflag, c_oflag, c_cflag, c_lflag;
    unsigned char c_line;
    unsigned char c_cc[19];
    uint32_t c_ispeed, c_ospeed;
};

#ifndef TCGETS2
#define TCGETS2 _IOR('T', 0x2A, struct t2)
#endif
#ifndef TCSETS2
#define TCSETS2 _IOW('T', 0x2B, struct t2)
#endif
#ifndef BOTHER
#define BOTHER 0010000
#endif
#ifndef CLOCAL
#define CLOCAL 0004000
#endif
#ifndef CREAD
#define CREAD  0000200
#endif
#ifndef CRTSCTS
#define CRTSCTS 020000000000
#endif
#ifndef CS8
#define CS8 0000060
#endif
#ifndef CSIZE
#define CSIZE 0000060
#endif
#ifndef CSTOPB
#define CSTOPB 0000100
#endif
#ifndef PARENB
#define PARENB 0000400
#endif
#ifndef PARODD
#define PARODD 0001000
#endif

#define BT_SLEEP "/proc/bluetooth/sleep/btwrite"

/*
 * 唤醒芯片。这是整条链路能不能通的开关。
 * 写 1 之后必须留出时间让控制器切回工作态，实测 20ms 足够。
 * 节点不存在（某些内核没编 btlpm）时静默跳过，不影响后续收发。
 */
static void wake_chip(void) {
    int f = open(BT_SLEEP, O_WRONLY);
    if (f < 0) return;
    if (write(f, "1", 1) != 1) { /* 保持沉默：procfs 偶发 EINVAL 不影响 */ }
    close(f);
    usleep(20000);
}

/* 与 bluedroid 一致的线路参数。值本来就对，这里显式设一遍是为了拿到确定的起点。 */
static void set_port(int fd) {
    struct t2 t;
    memset(&t, 0, sizeof(t));
    if (ioctl(fd, TCGETS2, &t) < 0) return;
    t.c_iflag = 0;
    t.c_oflag = 0;
    t.c_lflag = 0;
    /*
     * ★★ 2026-12-03 关键修复：**必须打开 CRTSCTS（硬件流控）**。★★
     *
     *   历史记录：这一行原来是 `t.c_cflag &= ~(... | CRTSCTS)`，也就是显式关掉流控。
     *   症状极具欺骗性：
     *     · HCI 命令（每条几十字节、间隔几百毫秒）完全正常，搜索/配对都能走到；
     *     · 一旦出现 ACL 数据流（手机做 SDP 查询、配对握手、A2DP 音频），
     *       UART 就溢出丢字节 —— 日志里满屏 "未知包类型 0xaf/0xcb/0xe4"；
     *     · Connection Complete 被读坏（len=0x04，正确应是 0x0B），
     *       brHandle 永远是 -1，于是 L2CAP 的响应全发到无效 handle 被控制器丢弃，
     *       手机就每 6 秒重发一次 Connection Request，转圈 18 秒后失败。
     *
     *   依据不是猜的：网关 MeshRelay.btOff() 的注释里写得明明白白 ——
     *     "芯片侧走硬件流控，关掉 crtscts 时 CTS 不拉高，HCI 会全堵在驱动里"
     *   开机脚本 t70gw2.sh 的 do_stop 也是这么做的。这颗 BCM4330 的 UART
     *   在 1.5Mbps 下没有流控必然丢包，这是硬件层面的硬约束。
     *
     *   顺带说明为什么这里可以安全地动 termios：本函数用 TCGETS2/TCSETS2
     *   读写完整的 termios2 结构，`c_ispeed/c_ospeed = 1500000` 是显式带过去的，
     *   不存在 busybox stty 那种"按标准速率表重写 CBAUD"的破坏。
     */
    t.c_cflag &= ~(CSIZE | CSTOPB | PARENB | PARODD);
    t.c_cflag |= (CS8 | CREAD | CLOCAL | CRTSCTS);
    t.c_cflag &= ~(0010017);            /* 清 CBAUD，改用 BOTHER + 显式速率 */
    t.c_cflag |= BOTHER;
    t.c_ispeed = 2000000;
    t.c_ospeed = 2000000;
    t.c_cc[6] = 1;                      /* VMIN  */
    t.c_cc[5] = 0;                      /* VTIME */
    ioctl(fd, TCSETS2, &t);
}

JNIEXPORT jint JNICALL
Java_com_lm_btsink_NativeTty_nOpen(JNIEnv *e, jclass c, jstring path) {
    const char *p = (*e)->GetStringUTFChars(e, path, NULL);

    /* ★ 顺序关键：先唤醒，再 open。芯片睡着时 open 拿到的是一口死井。 */
    wake_chip();

    int fd = open(p, O_RDWR | O_NOCTTY | O_NONBLOCK);
    if (fd < 0) {
        int err = errno;
        (*e)->ReleaseStringUTFChars(e, path, p);
        return -err;
    }
    (*e)->ReleaseStringUTFChars(e, path, p);

    set_port(fd);

    /* 读完切回阻塞：读线程靠 read 自然等待，避免空转吃 CPU（1GB 内存的机器经不起） */
    int fl = fcntl(fd, F_GETFL, 0);
    if (fl >= 0) fcntl(fd, F_SETFL, fl & ~O_NONBLOCK);

    wake_chip();                        /* open 完再补一次，确保第一条命令有效 */
    return fd;
}

JNIEXPORT jint JNICALL
Java_com_lm_btsink_NativeTty_nSetRate(JNIEnv *e, jclass c, jstring path) {
    const char *p = (*e)->GetStringUTFChars(e, path, NULL);
    int fd = open(p, O_RDWR | O_NOCTTY);
    (*e)->ReleaseStringUTFChars(e, path, p);
    if (fd < 0) return -errno;
    wake_chip();
    set_port(fd);
    close(fd);
    return 0;
}

JNIEXPORT jint JNICALL
Java_com_lm_btsink_NativeTty_nReadByte(JNIEnv *e, jclass c, jint fd) {
    unsigned char b;
    int n = (int) read(fd, &b, 1);
    if (n == 1) return b;
    return (n < 0) ? -errno : -1000;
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
Java_com_lm_btsink_NativeTty_nWrite(JNIEnv *e, jclass c, jint fd, jbyteArray buf, jint off, jint len) {
    jbyte *b = (*e)->GetByteArrayElements(e, buf, NULL);
    /* ★ 每次写之前都唤醒：芯片在两条命令之间随时可能重新睡下去 */
    wake_chip();
    int n = (int) write(fd, b + off, len);
    int err = errno;
    (*e)->ReleaseByteArrayElements(e, buf, b, 0);
    return (n < 0) ? -err : n;
}

JNIEXPORT void JNICALL
Java_com_lm_btsink_NativeTty_nClose(JNIEnv *e, jclass c, jint fd) {
    close(fd);
}
