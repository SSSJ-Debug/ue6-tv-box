#!/system/bin/sh
# UE6 显示模式守护
#   问题：系统默认 override size=480x272 / density=160（给内部小屏），
#         接 HDMI 也照用 -> 1080p 输出被拉伸 + 密度过低 -> 又糊又像手机布局。
#   方案：HDMI 接入 -> 1920x1080 / 320dpi（960x540dp，Android TV 标准）并重启桌面让它重排；
#         断开 -> 恢复 480x272 / 160，同样重启桌面。
# 部署位置：/data/local/tmp/hdmi_res.sh
LOG=/data/local/tmp/hdmi_res.log
HPD=/sys/class/amhdmitx/amhdmitx0/hpd_state
LAUNCHER=com.dangbei.tvlauncher
ACT=$LAUNCHER/com.dangbei.launcher.ui.main.MainActivity
log(){ echo "$(date '+%m-%d %H:%M:%S') $*" >> $LOG; }

# 单实例保护
if [ -f /data/local/tmp/hdmi_res.pid ]; then
  old=$(cat /data/local/tmp/hdmi_res.pid 2>/dev/null)
  [ -n "$old" ] && kill -0 $old 2>/dev/null && exit 0
fi
echo $$ > /data/local/tmp/hdmi_res.pid

apply_tv(){
  wm size 1920x1080
  wm density 320
  log "HDMI 接入 -> 1920x1080 / 320dpi（960x540dp）"
  sleep 2
  am force-stop $LAUNCHER
  sleep 1
  am start -n $ACT >/dev/null 2>&1
  log "桌面已重启以重新布局"
}
apply_panel(){
  wm size 480x272
  wm density 160
  log "HDMI 断开 -> 480x272 / 160dpi"
  # 必须重启桌面：否则它会保留 1080p 的 Surface 贴到小屏上，比例就错了
  sleep 2
  am force-stop $LAUNCHER
  sleep 1
  am start -n $ACT >/dev/null 2>&1
  log "桌面已重启以适配小屏"
}

log "hdmi_res 守护启动 hpd=$(cat $HPD 2>/dev/null)"
last=""
while true; do
  s=$(cat $HPD 2>/dev/null)
  if [ "$s" != "$last" ]; then
    if [ "$s" = "1" ]; then apply_tv; else apply_panel; fi
    last="$s"
  fi
  sleep 2
done
