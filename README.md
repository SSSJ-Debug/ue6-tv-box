# 优学精灵 UE6 改造全记录：从学习机到「电视盒子 + 蓝牙音箱」

> 一台优学派 UE6 学习机（Amlogic S912 / Android 7.1.2），在不换任何硬件的前提下，
> 被改造成能看直播电视、能被 iPhone / 安卓手机当蓝牙音箱用的电视盒子。
>
> 本文档记录**完整过程、每一处卡点和最终解法**，源码、脚本、二进制、视频全部开源，照着能复现。
>
> **全程不拆机、不接串口、不用 USB 线、不刷固件**：一根 HDMI 线接显示器开「USB 调试」，一根网线接路由器，电脑同网段 `adb connect <IP>:5555` 即可。第一次上手请直接看
> [`docs/00-不拆机复现指南.md`](docs/00-不拆机复现指南.md)。

<p align="left">
  <img alt="Android" src="https://img.shields.io/badge/Android-7.1.2%20(API%2025)-3DDC84?style=flat-square">
  <img alt="SoC" src="https://img.shields.io/badge/SoC-Amlogic%20S912-blue?style=flat-square">
  <img alt="Kernel" src="https://img.shields.io/badge/Kernel-3.14.29-orange?style=flat-square">
  <img alt="Root" src="https://img.shields.io/badge/Root-adb%20root%20直出-red?style=flat-square">
  <img alt="License" src="https://img.shields.io/badge/License-MIT-green?style=flat-square">
</p>

---

## 目录

| 章节 | 内容 |
|---|---|
| [一、这台机器是什么](#一这台机器是什么) | 硬件配置全表（芯片级，实测） |
| [二、最后做成了什么](#二最后做成了什么) | 六项改造成果 |
| [三、核心突破口](#三核心突破口) | 一句话讲清 root 与蓝牙音箱从哪来 |
| [四、文档索引](#四文档索引) | 10 篇详细文档 |
| [五、目录结构](#五目录结构) | 代码/脚本/成品在哪 |
| [六、快速开始](#六快速开始) | 想复现先看这里 |
| [七、关于「小优」语音助手](#七关于小优语音助手) | 一个没有收录进来的扩展方向 |
| [八、免责与边界](#八免责与边界) | 必读 |

---

## 一、这台机器是什么

![UE6 硬件配置表](docs/assets/hardware-spec-1080p.png)

**优学派 UE6**（标签型号 LB6）—— 一台学习机，正面 480×272 小屏 + "表情脸" + HDMI，
底层是 **Amlogic S912 / Beelink q201** 公版盒子方案（2020-01-14 厂商二次编译）。

| 类别 | 实测值 |
|---|---|
| SoC | **Amlogic S912**（`gxm`），8×Cortex-A53 @1.512 GHz，Mali-T820 |
| 内存 / 存储 | 2 GB（1.81 GB 可见 + 512 MB swap）/ 16 GB eMMC |
| 系统 | **Android 7.1.2 / API 25 / userdebug / test-keys**，内核 3.14.29 aarch64 |
| 显示 | 内部小屏 480×272（Amlogic panel 通道）+ HDMI 1080p60 |
| 蓝牙 | **Broadcom BCM4345C0**，HCI 4.1，`/dev/ttyS1` @ 2 Mbps + CRTSCTS |
| 网络 | Broadcom Wi-Fi + 百兆 eth0；USB 双 Host（无 OTG，ADB 只能走网络） |

详细参数、分区表、显示架构见 [`docs/01-硬件与系统真相.md`](docs/01-硬件与系统真相.md)。

---

## 二、最后做成了什么

| # | 改造 | 结果 |
|---|---|---|
| 1 | **拿到 root + 网络 ADB 固化** | `adb root` 直接成功（userdebug），5555 开机自动监听，重启不丢 |
| 2 | **换桌面、去推广** | 当贝 TV 桌面 5.0.2 接管 HOME；禁用原厂桌面 / 语音 / FOTA 后门 / 家长管控，hosts 拉黑 14 条厂商域名 |
| 3 | **变身蓝牙音箱** | 绕过原厂关闭的 A2DP Sink，**自研 HCI/L2CAP/SDP/AVDTP/SBC 主机栈**直接驱动 BCM4345C0；iPhone + 安卓双通、秒连、免配对码、0 丢包 |
| 4 | **HDMI 自动切换** | 接 HDMI → 1920×1080 / 320dpi（Android TV 布局）；拔线 → 480×272 / 160dpi；热插拔自动生效 |
| 5 | **开机提速到 35 秒** | 蓝牙补丁挪到 boot 早期并行做，开机 90s → 35s 蓝牙就绪，全程零人工干预 |
| 6 | **电视直播** | 自研 33 KB 播放器（本地 6 连接并行 HLS 代理），1080i 不卡，CCTV 实测正常 |

附带：配置卡（1080p / 4K）、10 秒白底开发过程视频（`docs/assets/dev-process-1080p.mp4`）。

---

## 三、核心突破口

> **这台机器最大的秘密是：它出厂就是 `userdebug` + `test-keys`，`adb root` 一句话就能拿到 root。**
> 难的不是提权，而是拿到 root 之后**怎么让一块"原厂根本不做音箱"的蓝牙芯片真的出声**。

- 原厂把 A2DP Sink 的资源开关关了，改 APK 重签又会和 `android.uid.bluetooth` 共享 UID 冲突
  → 干脆**禁用原厂蓝牙栈，直接接管 `/dev/ttyS1` 自己当主机**
- 用 REA 逆 `libbt-vendor.so` 拿到 BCM4345C0 的初始化时序：
  `HCI_Reset → 0xFC2E → 338 条 patchram → 0xFC4E → 0xFC18 切 2 Mbps → 2M 下 reset 验证`
- 搞清 iOS 的"推手窗口"：**收到 SDP `pdu=0x4`（102 字节 A2DP 记录）后 +25ms 主动发 AVDTP**，
  同时用白名单保证绝不推安卓
- 再逆出 `hw_lpm_set_wake_state` 是空壳（不碰 GPIO）→ 芯片只要不断电就不会"睡死"

每一条都有 HCI 回包 / 日志时间戳 / 反编译代码作证据，全程不靠猜。

---

## 四、文档索引

| # | 文档 | 讲什么 |
|---|---|---|
| 00 | [**不拆机复现：从开箱到 adb root 完整指南**](docs/00-不拆机复现指南.md) | **新朋友先看这篇**：准备清单、接线、开 USB 调试、找 IP、首次授权、拿 root、固化、常见问题与"千万别做" |
| 01 | [硬件与系统真相](docs/01-硬件与系统真相.md) | 芯片级参数、分区表、单 Display + panel 通道、厂商云现状 |
| 02 | [root 与 ADB 固化](docs/02-root与ADB固化.md) | 开 USB 调试、首次授权、`install-recovery.sh` 开机自启 5555、踩坑 9 条 |
| 03 | [换桌面与去推广](docs/03-换桌面与去推广.md) | 厂商三道闸门（PMC 管控 / 锁定态 / FallbackHome）、禁用清单、hosts、开机脚本 |
| 04 | [显示适配与 HDMI 自动切换](docs/04-显示适配与HDMI自动切换.md) | 为什么糊、`wm size/density`、为何必须重启桌面、`hdmi_res.sh` |
| 05 | [蓝牙音箱主机栈](docs/05-蓝牙音箱主机栈.md) | **最硬的一篇**：原厂栈为何不行、patchram、主机栈、iOS 推手窗口、失败方案、部署 |
| 06 | [开机自动化与提速](docs/06-开机自动化与提速.md) | 并行编排 90s→35s、时间构成、开机踩坑、验收清单 |
| 07 | [电视直播](docs/07-电视直播.md) | 33 KB 播放器、6 连接并行 HLS 代理、频道表、看门狗 |
| 08 | [踩坑总表](docs/08-踩坑总表.md) | 33 条血泪，按"最费时间"排序 |
| 09 | [小优语音助手（未收录说明）](docs/09-小优语音助手-未收录说明.md) | 我们试过的语音助手扩展方向 + 对后来者有用的结论 |

---

## 五、目录结构

```
ue6-tv-box/
├── README.md
├── LICENSE
├── docs/                              # 10 篇详细文档
│   ├── 00-不拆机复现指南.md
│   ├── 01-硬件与系统真相.md
│   ├── 02-root与ADB固化.md
│   ├── 03-换桌面与去推广.md
│   ├── 04-显示适配与HDMI自动切换.md
│   ├── 05-蓝牙音箱主机栈.md
│   ├── 06-开机自动化与提速.md
│   ├── 07-电视直播.md
│   ├── 08-踩坑总表.md
│   ├── 09-小优语音助手-未收录说明.md
│   └── assets/                        # 配置卡（1080p/4K）、硬件清单 HTML、开发过程视频
├── deploy/                            # 设备侧部署脚本
│   ├── ue6_bt.sh                      # 蓝牙开机编排（并行 + 重试 + 起栈）
│   ├── hdmi_res.sh                    # HDMI 分辨率/密度守护（单实例）
│   ├── run_sink.sh                    # 栈启动器（app_process32）
│   ├── install-recovery.append.sh     # 开机自启片段（追加到 install-recovery.sh）
│   ├── a2dp_push_macs.example.txt     # 推手白名单示例（只写 iPhone MAC）
│   └── prebuilt/                      # 可直接推设备的成品：btsink.jar libsbcjni.so bcmpatch btprobe
├── src/
│   ├── btsink/                        # A2DP Sink 主机栈（Java 源码 + build.sh）
│   │   ├── java/com/lm/btsink/*.java
│   │   └── build.sh
│   └── tools/                         # 原生工具与 SBC 解码器
│       ├── bcmpatch.c                 # BCM4345C0 patchram + 切 2M
│       ├── btprobe.c                  # 芯片健康探测
│       ├── ttyfix_2M.c                # 2M 串口 JNI 参考
│       └── sbc/                       # Open Interface SBC 解码器 + sbcjni.c
└── app/
    └── tv/                            # 「看电视」直播 App（源码 + build_tv.sh + 示例频道表）
```

> 不随仓库分发的东西：`BCM4345C0.hcd`（请从自己设备 `/etc/bluetooth/` 取）、
> `a2dp_keys.txt`（配对密钥，首次配对自动生成）、当贝桌面 APK（第三方应用）、
> 任何真实 IPTV 频道源、以及「小优」语音助手相关的一切。

---

## 六、快速开始

### 你手上也有一台 UE6 / LB6

> **零拆机、零刷机**：不需要开后盖、不需要 UART/TTL、不需要 USB 数据线、不需要刷机工具。
> 只需要 HDMI 线 + 显示器、网线（接路由器）、USB 鼠标、一台同网段电脑。

0. **先读 [`docs/00-不拆机复现指南.md`](docs/00-不拆机复现指南.md)**：照着走完「接线 → HDMI 显示器上开开发者选项和 USB 调试 → 找 IP → `adb connect` → 显示器点『允许』→ `adb root`」。
1. 再读 [`docs/02`](docs/02-root与ADB固化.md)：把 5555 写进 `install-recovery.sh` 做成开机自启，
   之后重启不再需要 HDMI，`adb connect <IP>:5555 && adb root && adb remount` 直接用。
2. **换桌面** [`docs/03`](docs/03-换桌面与去推广.md)：装当贝桌面，禁用原厂桌面/语音/门禁。
3. **写开机钩子**：备份 `/system/bin/install-recovery.sh`，把
   [`deploy/install-recovery.append.sh`](deploy/install-recovery.append.sh) 追加进去。
4. **部署蓝牙音箱**（[`docs/05`](docs/05-蓝牙音箱主机栈.md) 第十二节）：

```bash
adb root && adb remount
adb push deploy/prebuilt/* deploy/run_sink.sh deploy/ue6_bt.sh deploy/hdmi_res.sh /data/local/tmp/
adb shell "cp /etc/bluetooth/BCM4345C0.hcd /data/local/tmp/"
adb shell chmod 755 /data/local/tmp/{bcmpatch,btprobe,run_sink.sh,ue6_bt.sh,hdmi_res.sh}
adb shell chmod 755 /data/local/tmp/libsbcjni.so
adb shell chmod 644 /data/local/tmp/{btsink.jar,BCM4345C0.hcd}
# 白名单只写你自己的 iPhone MAC（安卓不要写）
adb shell "echo '<IPHONE-MAC>' > /data/local/tmp/a2dp_push_macs.txt"
adb reboot
```

5. **电视直播**（可选）：`./app/tv/build_tv.sh` 编译（先换成自己的合法频道源），`adb install -r app/tv/tv.apk`。

### 你只是想看"蓝牙音箱怎么绕开原厂栈"

直接跳 [`docs/05-蓝牙音箱主机栈.md`](docs/05-蓝牙音箱主机栈.md)：
第四节（REA 逆 `libbt-vendor.so`）、第八节（iOS 推手窗口）、第九节（安卓白名单）是整件事的技术核心。

### 编译源码

```bash
# 主机栈（javac + d8 -> btsink.jar）
JAVA_HOME=/path/to/jdk D8=$ANDROID_HOME/build-tools/34.0.0/d8 \
AJAR=$ANDROID_HOME/platforms/android-19/android.jar ./src/btsink/build.sh

# 电视直播 App
JAVA_HOME=/path/to/jdk SDK=$ANDROID_HOME ./app/tv/build_tv.sh
```

---

## 七、关于「小优」语音助手

开发到最后，我们还在 UE6 上验证过一个扩展玩法：把小智（xiaozhi）Android 客户端移植过来，
改名「小优」，并复用原厂桌面的表情素材做待机 / 聆听 / 思考 / 说话动画。

**这部分没有收录进本仓库**：上游客户端未附开源许可证、依赖个人小智云端账号与设备绑定，
而且语音助手只是 UE6 的一个可玩扩展方向，不属于"电视盒子 + 蓝牙音箱"的核心改造。
我们把踩过的坑（API 25 悬浮窗、Android 7 前台判断、原厂表情素材位置等）整理在了
[`docs/09-小优语音助手-未收录说明.md`](docs/09-小优语音助手-未收录说明.md)，
欢迎社区自行实现，做出更好用的语音助手。

---

## 八、免责与边界

- 本项目为**个人设备改造与学习记录**，所有操作均在自己合法持有的设备上进行。
- **不含任何厂商固件、原厂 APK、闭源二进制**（`BCM4345C0.hcd` 请从自己设备提取，仓库不附带）。
- 仓库内代码全部为本项目自行编写，或是对**公开协议**（Bluetooth HCI / L2CAP / SDP / AVDTP / SBC、
  HTTP/HLS、Android 公开 API）的实现；SBC 解码器来自 Open Interface 官方开源实现。
- 文中保留的厂商**包名、Activity 名、服务名**属于互操作性所需标识，不含厂商代码。
- **风险自负**：改 `install-recovery.sh`、`pm disable`、改系统分区都可能让设备起不来，
  动手前先备份原文件。
- 请勿将本项目用于商业侵权、绕过付费服务、分发盗版内容或侵犯他人设备的行为。

## License

代码部分采用 [MIT](LICENSE)。文档部分 CC BY 4.0。
