#!/bin/bash
# Builds dist/rf3s-port.apk without Gradle. Works in Git Bash on Windows, and in bash on Linux and macOS.
# Needs: JDK 11 or newer, CMake, Ninja, and the Android SDK with build-tools, platform and NDK (see README.md).
set -e
cd "$(dirname "$0")/.."
: "${ANDROID_HOME:?Set ANDROID_HOME to your Android SDK folder}"
BT_VERSION=${BT_VERSION:-36.0.0}; API=${API:-36}; NDK_VERSION=${NDK_VERSION:-28.2.13676358}
NDK=${ANDROID_NDK_ROOT:-$ANDROID_HOME/ndk/$NDK_VERSION}; BT=$ANDROID_HOME/build-tools/$BT_VERSION; J=$ANDROID_HOME/platforms/android-$API/android.jar
case "$(uname -s)" in MINGW*|MSYS*|CYGWIN*) X=.exe; HOST=windows-x86_64;; Darwin) X=; HOST=darwin-x86_64;; *) X=; HOST=linux-x86_64;; esac
for f in "$BT/aapt2$X" "$J" "$NDK/build/cmake/android.toolchain.cmake"; do [ -f "$f" ] || { echo "Missing: $f"; exit 1; }; done

cmake -S android -B build/android -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_TOOLCHAIN_FILE="$NDK/build/cmake/android.toolchain.cmake" -DANDROID_ABI=arm64-v8a -DANDROID_PLATFORM=android-29
cmake --build build/android

B=build/apk; rm -rf build/apk; mkdir -p $B/classes $B/dex $B/lib/arm64-v8a $B/gen dist
"$BT/aapt2$X" compile --dir android/res -o $B/res.zip
"$BT/aapt2$X" link -o $B/base.apk -I "$J" --manifest android/AndroidManifest.xml $B/res.zip --java $B/gen
find android/java $B/gen -name '*.java' > $B/sources.txt
javac -encoding UTF-8 -nowarn -source 11 -target 11 -classpath "$J" -d $B/classes @$B/sources.txt
(cd $B/classes && jar cf ../classes.jar .)
java -cp "$BT/lib/d8.jar" com.android.tools.r8.D8 --release --min-api 29 --lib "$J" --output $B/dex $B/classes.jar
STRIP=$NDK/toolchains/llvm/prebuilt/$HOST/bin/llvm-strip$X
"$STRIP" -o $B/lib/arm64-v8a/libmain.so build/android/libmain.so
cp $B/base.apk $B/u.apk
(cd $B && jar uf u.apk -C dex classes.dex lib/arm64-v8a/libmain.so)
"$BT/zipalign$X" -f -p 4 $B/u.apk $B/a.apk
# Your own debug key, made on the first build. It is not in the repository; keep it to be able to update your installed app.
K=android/debug.keystore
[ -f $K ] || keytool -genkeypair -keystore $K -storepass android -keypass android -alias debug -keyalg RSA -keysize 2048 -validity 10000 -dname "CN=Debug"
java -jar "$BT/lib/apksigner.jar" sign --ks $K --ks-pass pass:android --out dist/rf3s-port.apk $B/a.apk
java -jar "$BT/lib/apksigner.jar" verify dist/rf3s-port.apk
ls -l dist/rf3s-port.apk
