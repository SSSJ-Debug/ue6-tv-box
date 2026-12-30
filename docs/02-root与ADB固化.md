# 02 · 从黑盒到 root：ADB 打开与开机自启固化

> 记录时间：2026-12-10

---

## 一、最终成果

```bash
# 设备联网后，任意一台同网段机器：
adb connect <DEVICE_IP>:5555
adb root                     # 直接成功，无需提权链
adb shell id                 # uid=0(root)  context=u:r:su:s0
```

**关键结论：这台设备重启后 5555 会自动开、adbd 会自动以可提权状态运行。**
原因有三层，缺一不可：

1. 固件是 **`userdebug` + `test-keys`**（`ro.build.type=userdebug`、`ro.debuggable=1`）
   → `adb root` 天然可用；
2. 厂商固件里 `service.adb.tcp.port` 默认就是 `5555`（出厂调试用）；
3. 我们把 **「开机设置 TCP 端口并重启 adbd」** 写进了系统自启脚本（见第三节），
   解决重启后属性被清空的问题。

---

## 二、怎么进到"能开 USB 调试"这一步

### 2.1 设备形态（重要，别被外观骗了）

- 正面有一块 **480×272** 的小屏 + 一个"表情脸"
- 但 **Android 只有 1 个 Display**（`local:0`，1920×1080）
- 小屏只是 Amlogic 的 **panel 输出通道**（`/sys/class/display/mode = panel`），
  是把 1080p 帧缓冲缩放后送 480×272 面板，**不是第二块安卓屏**
- 厂商桌面用 **`SYSTEM_ALERT_WINDOW` 悬浮窗**在整屏之上画表情 → 看着"小屏只有表情"

### 2.2 必须外接 HDMI 才能操作（不用拆机！）

**全程不需要拆机、不需要接 UART/TTL、不需要刷机。** 没有 HDMI 就没有可导航的界面（原厂桌面在无 HDMI 时只画一个表情），所以第一次准备一根 HDMI 线接任意显示器/电视：

1. `设置 → 关于本机`
2. 找到 **版本号**，连续点击：
   - 我们实测前几次可能弹出 **工厂测试模式**（产线硬件自检菜单，13 项，**没有 ADB 开关**，别在这里浪费时间）→ 按返回退出，继续点版本号；
   - 继续点直到出现「您已处于开发者模式」（标准 Android 是 7 次，多点无害）。
3. 返回上一级，进入新出现的 **开发者选项**
4. 打开 **USB 调试**（这是让 `adbd` 在 5555 监听的总开关；在此之前全端口扫描为 0）
5. 机身上插一个 **USB 鼠标**（遥控器在某些桌面下导航不灵，鼠标最稳）

> 机身两个 USB-A 口全是 **Host**，没有 device/OTG 控制器 —— A-A 数据线接电脑不会有任何反应。
> **ADB 只能走网络**：设备用网线接路由器（或连 WiFi），电脑在同一局域网 `adb connect <设备IP>:5555`。
> 找不到设备 IP 时：看路由器 DHCP 列表，或用 `nmap -p 5555 --open 192.168.1.0/24` 扫同网段，
> 或用 `nc -z` 逐 IP 探测 5555。完整步骤、网络拓扑图、授权弹窗处理和故障排查见
> [`00-不拆机复现指南.md`](00-不拆机复现指南.md)。

### 2.3 首次连接要授权

```bash
adb connect <DEVICE_IP>:5555
# → failed to authenticate / device unauthorized   ← 这是正常的
```

**此时屏幕上会弹「允许 USB 调试吗？」→ 勾选「一律允许使用这台计算机进行调试」→ 允许。**

> 授权记录存在 `/data/misc/adb/adb_keys`，之后同一台电脑不用再点。

### 2.4 提权与挂载

```bash
adb root
adb shell id          # uid=0(root) gid=0(root) ... context=u:r:su:s0
adb shell getenforce  # Permissive
adb remount           # 或 mount -o rw,remount /system
```

---

## 三、关键改造：把 TCP ADB 做成开机自启

### 3.1 为什么必须做

`persist.adb.tcp.port` 这个属性，**只有 ROM 的 init 里写了转发规则才会生效**。
本机固件没有这条规则，所以重启后 `service.adb.tcp.port` 被清空 → 5555 关闭 → 失联。

### 3.2 找到的可靠自启点

```bash
$ getprop | grep init.svc.flash
[init.svc.flash_recovery]: [stopped]
```

存在 `flash_recovery` 服务 → 说明 **`/system/bin/install-recovery.sh` 每次开机都会以 root 执行一次**。
这是最干净的自启挂点（不用改 ramdisk、不用重编 init.rc）。

### 3.3 改造内容

原文件（AOSP 标准 OTA patch 脚本，会被完整保留）：

```sh
#!/system/bin/sh
if ! applypatch -c EMMC:/dev/block/recovery:<size>:<sha1>; then
  applypatch  EMMC:/dev/block/boot:<size>:<sha1> EMMC:/dev/block/recovery <sha1> <size> <sha1>:/system/recovery-from-boot.p \
    && log -t recovery "Installing new recovery image: succeeded" \
    || log -t recovery "Installing new recovery image: failed"
else
  log -t recovery "Recovery image already installed"
fi
```

在**末尾追加**（完整片段见 [`deploy/install-recovery.append.sh`](../deploy/install-recovery.append.sh)）：

```sh
# ==== 开机自动开启网络 ADB（5555）====
setprop persist.adb.tcp.port 5555
setprop service.adb.tcp.port 5555
stop adbd
start adbd
log -t ue6adb "adb tcp 5555 enabled at boot"
```

### 3.4 部署命令

```bash
adb root
adb shell "mount -o rw,remount /system"
# 改造前先拉一份备份（务必）
adb pull /system/bin/install-recovery.sh install-recovery.sh.orig
# 追加内容后推回
adb push install-recovery.sh /system/bin/install-recovery.sh
adb shell "chmod 755 /system/bin/install-recovery.sh"
```

### 3.5 验证

重启后：

```bash
$ for i in $(seq 1 20); do nc -z <DEVICE_IP> 5555 && echo OK && break; sleep 4; done
OK
$ adb connect <DEVICE_IP>:5555 && adb shell getprop service.adb.tcp.port
5555
```

**实测：重启后 5555 自动监听，`adb root` 仍可直接提权。**

---

## 四、root 是怎么来的（完整链路）

```
userdebug 固件（ro.debuggable=1、test-keys）
        ↓
开发者选项打开 USB 调试 → adbd 允许 root 重启
        ↓
adb root  →  adbd 以 uid=0 重启
        ↓
uid=0(root)  context=u:r:su:s0
```

### 4.1 关键属性证据

```
ro.build.type            = userdebug
ro.debuggable            = 1
ro.build.tags            = test-keys
ro.build.fingerprint     = Beelink/q201/q201:7.1.2/NHG47L/<date>:userdebug/test-keys
ro.board.platform        = gxm          # Amlogic S912 平台代号
ro.boot.hardware         = amlogic
ro.build.host            = <VENDOR_PC>  # 厂商二次编译主机名
ro.serialno              = <SN>
```

### 4.2 为什么无需提权链

- `ro.debuggable=1` → `adbd` 支持 `root` 命令（AOSP 标准行为）
- `test-keys` → 系统镜像用 AOSP 测试密钥签名，**可自行签发 OTA / 系统应用**
- 因此**不存在"需要打内核提权漏洞"的问题**，一步到 root

---

## 五、一路踩过的坑（按时间顺序，全部实测）

| # | 现象 | 根因 | 解法 |
|---|---|---|---|
| 1 | 全端口扫不出任何服务 | 设备无任何监听服务，ADB 端口在"USB 调试"开启前不监听 | 必须先开 USB 调试 |
| 2 | A-A 数据线连电脑毫无反应 | 机身两个 USB-A **全是 host**，无 device/OTG 控制器（`dmesg` 连 port connect 都没有） | 放弃 USB，只走网络 |
| 3 | `adb connect` 报 `failed to authenticate` | 未授权 RSA | 屏幕点"允许" |
| 4 | 重启后 5555 消失 | `persist.adb.tcp.port` 无 init 转发规则 | 改 `install-recovery.sh` |
| 5 | 重启后黑屏 | `com.android.tv.settings/.system.FallbackHome` 抢占 HOME（它本身就是纯黑屏组件） | 禁用该包（见 03） |
| 6 | 换桌面后小屏仍显示"表情" | 厂商桌面用 `SYSTEM_ALERT_WINDOW` 悬浮窗盖全屏，禁用后进程未死 | `pm disable-user` + `kill -9` |
| 7 | 小屏文字看不清 | Android 按 1080p 渲染后缩到 480×272 | `wm size 480x272` + `wm density 160` |
| 8 | 锁屏 scrim 盖住界面 | `locksettings` 二进制缺失，无法命令行解锁 | `settings put secure lockscreen.disabled 1` + 重启 |
| 9 | `input tap` 点不到按钮 | `wm size` 改动后输入坐标空间变为 480×272，不是 1080p | 用 `uiautomator dump` 读真实 bounds 再点 |

---

## 六、常用命令速查

```bash
# 连接与提权
adb connect <IP>:5555
adb root && adb wait-for-device

# 分区布局（Amlogic，/dev/block/ 下是符号链接）
#  p1 bootloader  p2 reserved  p3 cache   p4 env    p5 logo
#  p6 recovery    p7 rsv       p8 tee     p9 crypt  p10 misc
#  p11 boot       p12 system   p13 data
adb exec-out "dd if=/dev/block/boot" > boot.img

# 应用管理
adb shell pm list packages -U | grep <pkg>
adb shell pm disable-user --user 0 <pkg>
adb shell pm list packages -d           # 查看已禁用

# 显示（小屏适配）
adb shell wm size 480x272
adb shell wm density 160
adb shell wm size reset

# 截图（物理 1080p）
adb exec-out screencap -p > s.png
# 想预览小屏真实观感：sips -z 272 480 s.png --out panel.png

# UI 自动化（坐标以 wm size 后的空间为准）
adb shell uiautomator dump /sdcard/ui.xml && adb shell cat /sdcard/ui.xml
adb shell input tap X Y
```
