#!/bin/bash
# Programı derler. Kip yazılmazsa release, platform yazılmazsa Linux'tur.
#
#   ./compile.sh                      ./main
#   ./compile.sh debug                build/debug/main
#   ./compile.sh release --android    yayınlanacak APK
#   ./compile.sh debug --android      deneme APK'sı
#   ./compile.sh release --watch      akıllı saatin APK'sı
#
# Linux derlemesi, editörün (clangd) okuduğu compile_commands.json'u da yeniler.
set -euo pipefail
cd "$(dirname "$0")"

usage() {
    sed -n '2,8s/^# \{0,1\}//p' compile.sh
    exit "$1"
}

mode=release platform=linux
for argument in "$@"; do
    case "${argument,,}" in
        debug | --debug) mode=debug ;;
        release | --release) mode=release ;;
        linux | --linux) platform=linux ;;
        android | --android) platform=android ;;
        watch | --watch) platform=watch ;;
        --) ;;  # "-- android" da olur
        -h | --help) usage 0 ;;
        *) echo "compile.sh: '$argument' anlaşılmadı" >&2; usage 2 >&2 ;;
    esac
done

if [ $platform = android ]; then  # araçlarını Makefile getirir
    if [ $mode = debug ]; then exec make android; else exec make android-apk; fi
fi

if [ $platform = watch ]; then
    if [ $mode = debug ]; then exec make watch; else exec make watch-apk; fi
fi

# Pencere kitaplığı (GLFW) ortamda yoksa shell.nix getirir.
if ! echo '#include <GLFW/glfw3.h>' | ${CXX:-c++} -E -x c++ - >/dev/null 2>&1 && [ -z "${VAKIT_IN_SHELL:-}" ] && command -v nix-shell >/dev/null; then
    VAKIT_IN_SHELL=1 exec nix-shell shell.nix --run "./compile.sh $mode"
fi

if [ $mode = debug ]; then
    build=build/debug program=build/debug/main
    cmake -S . -B $build -DCMAKE_BUILD_TYPE=Debug >/dev/null
    cmake --build $build -j"$(nproc)" --target main
else
    build=build/pc program=./main
    make -j"$(nproc)" main
fi
ln -sf $build/compile_commands.json compile_commands.json
echo "Hazır: $program"
