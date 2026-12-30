#!/system/bin/sh
# 启动自研 A2DP Sink 主机栈（必须 32 位 app_process32）
# 部署位置：/data/local/tmp/run_sink.sh
cd /data/local/tmp || exit 1
export CLASSPATH=/data/local/tmp/btsink.jar
exec /system/bin/app_process32 /system/bin com.lm.btsink.BtSink >> /data/local/tmp/btsink.out 2>&1
