#!/system/bin/sh
# install-recovery.sh 的追加片段示例（不是完整文件！）
#
# 原文件 /system/bin/install-recovery.sh 是 AOSP 标准的 OTA patch 脚本，
# 每次开机由 init 以 root 执行一次（init.svc.flash_recovery）。
# 正确做法：先备份原文件，再把下面内容 **追加到原文件末尾**，不要整体覆盖。
#
#   adb root && adb remount
#   adb pull /system/bin/install-recovery.sh install-recovery.sh.orig
#   cat deploy/install-recovery.append.sh >> install-recovery.sh.orig
#   adb push install-recovery.sh.orig /system/bin/install-recovery.sh
#   adb shell chmod 755 /system/bin/install-recovery.sh

# ==== 1) 开机自动开启网络 ADB（5555） ====
setprop persist.adb.tcp.port 5555
setprop service.adb.tcp.port 5555
stop adbd
start adbd
log -t ue6adb "adb tcp 5555 enabled at boot"

# ==== 2) 关闭厂商家长管控闸门 ====
setprop noah.pmc.enable 0

# ==== 3) 开机自动进桌面（先起系统应用解除锁定态，再起当贝） ====
(
  for i in 1 2 3 4 5; do
    sleep 12
    am start -n com.android.settings/.Settings >/dev/null 2>&1
    sleep 4
    am start -n com.dangbei.tvlauncher/com.dangbei.launcher.ui.main.MainActivity >/dev/null 2>&1
  done
) &

# ==== 4) 蓝牙音箱开机编排 + HDMI 分辨率守护（setsid 脱离会话，后台常驻） ====
setsid /system/bin/sh /data/local/tmp/ue6_bt.sh >/dev/null 2>&1 &
setsid /system/bin/sh /data/local/tmp/hdmi_res.sh >/dev/null 2>&1 &
