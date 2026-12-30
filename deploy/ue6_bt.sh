#!/system/bin/sh
# UE6 蓝牙音箱开机编排（并行版）
# 思路：补丁只需要串口 + 电源，不依赖 Android 框架 —— 开机一开始就并行做，
#       等 zygote 起来（约 15s）时补丁往往已完成，直接起栈 => 蓝牙几乎与系统同时就绪。
#
# 部署位置：/data/local/tmp/ue6_bt.sh
# 依赖文件（同目录）：btprobe bcmpatch BCM4345C0.hcd run_sink.sh btsink.jar libsbcjni.so
# 推手白名单：/data/local/tmp/a2dp_push_macs.txt（iPhone 需写入其 MAC，每行一个）
LOG=/data/local/tmp/ue6_bt.log
OUT=/data/local/tmp/btsink.out
RF=/sys/class/rfkill/rfkill0/state
log(){ echo "$(date '+%m-%d %H:%M:%S') $*" >> $LOG; }
kill_sink(){ for p in $(ps | grep app_process32 | awk '{print $2}'); do kill -9 $p; done; }

log "=== 编排开始（并行） ==="

# --- 阶段 1：尽早把芯片修好（不依赖框架） ---
i=0
while [ $i -lt 40 ]; do
  [ -e $RF ] && break
  sleep 1; i=$((i+1))
done
log "rfkill 就绪（${i}s）"

R=$(/data/local/tmp/btprobe 2>/dev/null)
log "初探: $R"
if [ "$R" != "OK 2M patched" ]; then
  try=0
  while [ $try -lt 8 ]; do
    try=$((try+1))
    echo 0 > $RF; sleep 4; echo 1 > $RF; sleep 1
    /data/local/tmp/bcmpatch /data/local/tmp/BCM4345C0.hcd >> $LOG 2>&1
    if grep -q "reply 7: 04 0e 04 01 03 0c 00" $LOG; then log "第 $try 轮成功"; break; fi
    log "第 $try 轮失败，2 秒后重试"; sleep 2
  done
fi

# --- 阶段 2：等框架可用，禁用原厂蓝牙后起栈 ---
i=0
while [ $i -lt 60 ]; do
  [ "$(getprop init.svc.zygote)" = "running" ] && [ -x /system/bin/app_process32 ] && break
  sleep 1; i=$((i+1))
done
sleep 4
log "zygote 就绪，禁用 bluedroid 并起栈"
pm disable-user --user 0 com.android.bluetooth >/dev/null 2>&1
for k in 1 2 3; do P=$(pidof com.android.bluetooth); [ -n "$P" ] && { kill -9 $P; sleep 1; } || break; done
# 注意：这里不写死任何手机的 MAC。没有白名单文件时只告警，由你按自己的手机 MAC 创建：
#   echo "<IPHONE-MAC>" > /data/local/tmp/a2dp_push_macs.txt
[ -f /data/local/tmp/a2dp_push_macs.txt ] || log "警告: 缺少 /data/local/tmp/a2dp_push_macs.txt（iPhone 需写入其 MAC）"
kill_sink
rm -f $OUT
setsid /data/local/tmp/run_sink.sh &
sleep 4
log "--- 结果 ---"; grep -E "已就绪" $OUT 2>/dev/null | tail -1 >> $LOG
log "=== 编排结束 ==="
