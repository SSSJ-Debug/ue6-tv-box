#!/bin/bash
# 编译 UE6 A2DP Sink 主机栈（src/btsink/java -> btsink.jar）
#
# 需要准备三个环境变量：
#   JAVA_HOME  JDK（含 javac / jar，JDK 8+ 即可，本机实测 JDK 17）
#   D8         Android SDK build-tools 里的 d8（如 $ANDROID_HOME/build-tools/34.0.0/d8）
#   AJAR       android.jar（API 19+ 即可，本机实测 android-4.4.2 的 android.jar 可编译）
#
# 示例：
#   JAVA_HOME=/path/to/jdk D8=$ANDROID_HOME/build-tools/34.0.0/d8 \
#   AJAR=$ANDROID_HOME/platforms/android-19/android.jar ./build.sh
set -e
: "${JAVA_HOME:?请设置 JAVA_HOME}"
: "${D8:?请设置 D8 指向 Android SDK 的 d8}"
: "${AJAR:?请设置 AJAR 指向 android.jar}"
P="$(cd "$(dirname "$0")" && pwd)"
cd "$P"
rm -rf out; mkdir -p out/classes out/dex
find src -name '*.java' > out/srcs.txt
"$JAVA_HOME/bin/javac" -source 8 -target 8 -nowarn -bootclasspath "$AJAR" -d out/classes @out/srcs.txt 2>&1 | grep -v "^注" || true
[ -f out/classes/com/lm/btsink/BtSink.class ] || { echo "编译失败"; exit 1; }
find out/classes -name '*.class' > out/classes.txt
"$D8" --min-api 19 --lib "$AJAR" --output out/dex $(cat out/classes.txt) 2>&1 | tail -2
cd out/dex && "$JAVA_HOME/bin/jar" cf ../../btsink.jar classes.dex && cd ../..
ls -l btsink.jar | awk '{print "jar:",$5,"字节"}'
