#!/usr/bin/env bash
# MuseNX2 — SPDX-License-Identifier: MIT
# Builds dist/MuseNX2-Bridge-VERSION.apk with what Debian and Ubuntu have, with no Android Studio and no Gradle:
#   sudo apt install aapt apksigner dalvik-exchange zipalign android-sdk-platform-23 openjdk-17-jdk-headless
# The key is made here the first time, in .deps/android.p12, and is never committed. Keep yours: Android only takes an
# update that is signed with the same one.
set -euo pipefail
cd "$(dirname "$0")/.."
version=$(cat VERSION) app=android/bridge out=build/android jar=${ANDROID_JAR:-/usr/lib/android-sdk/platforms/android-23/android.jar} key=.deps/android.p12
for t in aapt apksigner dalvik-exchange zipalign javac keytool; do command -v $t >/dev/null || { echo "MuseNX2: $t is missing; see the top of $0" >&2; exit 1; }; done
[[ -f $jar ]] || { echo "MuseNX2: $jar is missing" >&2; exit 1; }
grep -q "versionName=\"$version\"" $app/AndroidManifest.xml || { echo "MuseNX2: the manifest does not say $version" >&2; exit 1; }
rm -rf build/android; mkdir -p $out/classes $out/gen dist .deps
aapt package -f -m -J $out/gen -M $app/AndroidManifest.xml -S $app/res -I "$jar" -F $out/raw.apk
javac -nowarn -Xlint:-options -source 8 -target 8 -encoding UTF-8 -bootclasspath "$jar" -d $out/classes $(find $app/src $out/gen -name '*.java')
dalvik-exchange --dex --min-sdk-version=26 --output=$out/classes.dex $out/classes
(cd $out && aapt add raw.apk classes.dex >/dev/null)
zipalign -f 4 $out/raw.apk $out/aligned.apk
if [[ ! -f $key ]]; then
  (umask 077; head -c 24 /dev/urandom | base64 | tr -d '/+=\n' > $key.pass)
  keytool -genkeypair -keystore $key -storetype PKCS12 -storepass:file $key.pass -alias musenx2 -keyalg EC -groupname secp256r1 -validity 10000 -dname "CN=MuseNX2 Bridge (amariscalc)" 2>/dev/null
  chmod 600 $key
fi
apksigner sign --ks $key --ks-pass file:$key.pass --min-sdk-version 26 --out "dist/MuseNX2-Bridge-$version.apk" $out/aligned.apk
apksigner verify --min-sdk-version 26 "dist/MuseNX2-Bridge-$version.apk"
rm -f dist/*.idsig
echo "dist/MuseNX2-Bridge-$version.apk ($(stat -c %s "dist/MuseNX2-Bridge-$version.apk") bytes)"
