#!/bin/bash
# build_tv.sh —— 编译「看电视」App（Android 4.4 / API19 / armv7，无第三方依赖）
#
# 需要准备的环境变量：
#   JAVA_HOME  JDK（含 javac / keytool）
#   SDK        Android SDK 根目录（需要 build-tools 里的 aapt / zipalign / apksigner、
#              platform 里的 android.jar —— 默认取 API 19 android-4.4.2，或自行指定 AJAR）
#   D8_JAR     d8 所在 jar（Android SDK build-tools 里 lib/d8.jar，或 r8.jar）
#
# 签名：首次运行会在本目录生成 tv.jks（口令 tv123456，仅测试用）；
#       要发布/长期使用请换成你自己的 keystore。
set -e
: "${JAVA_HOME:?请设置 JAVA_HOME}"
: "${SDK:?请设置 SDK 指向 Android SDK 根目录}"
export PATH="$JAVA_HOME/bin:$PATH"

BT="${BT:-$SDK/build-tools/34.0.0}"
AJAR="${AJAR:-$SDK/platforms/android-19/android.jar}"
D8_JAR="${D8_JAR:-$BT/lib/d8.jar}"

P="$(cd "$(dirname "$0")" && pwd)"
B="$P/build"
PKG=com.lm.tv

rm -rf "$B"; mkdir -p "$B/gen" "$B/classes" "$B/dex"

echo "==> [1/5] aapt 打包资源（含 assets/channels.txt）"
"$BT/aapt" package -f -m \
    -J "$B/gen" \
    -M "$P/AndroidManifest.xml" \
    -S "$P/res" \
    -A "$P/assets" \
    -I "$AJAR" \
    -F "$B/res.apk"

echo "==> [2/5] javac 编译"
find "$P/src" "$B/gen" -name "*.java" > "$B/sources.txt"
javac -nowarn -source 8 -target 8 \
    -bootclasspath "$AJAR" \
    -classpath "$AJAR" \
    -d "$B/classes" \
    @"$B/sources.txt" 2>&1 | grep -v "^注:" | grep -v "bootstrap class path" || true

PKGP=$(echo "$PKG" | tr '.' '/')
if [ ! -f "$B/classes/$PKGP/MainActivity.class" ]; then
    echo "!!! 编译失败"; exit 1
fi

echo "==> [3/5] d8 转 dex"
java -cp "$D8_JAR" com.android.tools.r8.D8 \
    --min-api 19 --lib "$AJAR" --output "$B/dex" \
    $(find "$B/classes" -name "*.class")

echo "==> [4/5] 合入 + zipalign"
cp "$B/res.apk" "$B/unsigned.apk"
cd "$B/dex" && zip -q -X "$B/unsigned.apk" classes.dex
"$BT/zipalign" -f -p 4 "$B/unsigned.apk" "$B/aligned.apk"

echo "==> [5/5] 签名"
KS=$P/tv.jks
if [ ! -f "$KS" ]; then
    keytool -genkeypair -keystore "$KS" -alias tv -keyalg RSA -keysize 2048 \
        -validity 10000 -storepass tv123456 -keypass tv123456 \
        -dname "CN=LM,OU=LM,O=LM,L=SZ,ST=GD,C=CN" >/dev/null 2>&1
fi
"$BT/apksigner" sign --ks "$KS" --ks-key-alias tv \
    --ks-pass pass:tv123456 --key-pass pass:tv123456 \
    --min-sdk-version 19 \
    --out "$P/tv.apk" "$B/aligned.apk"

ls -la "$P/tv.apk"
echo "OK -> $P/tv.apk"
