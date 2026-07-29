#!/usr/bin/env bash
set -euo pipefail

script_dir="$(
    cd -- "$(dirname -- "${BASH_SOURCE[0]}")"
    pwd
)"
project_root="$(
    cd -- "${script_dir}/.."
    pwd
)"

if (( $# > 1 )); then
    printf '用法：%s [构建目录]\n' "$0" >&2
    exit 2
fi

build_dir="${project_root}/build"

if (( $# == 1 )); then
    case "$1" in
        /*)
            build_dir="$1"
            ;;
        *)
            build_dir="${project_root}/$1"
            ;;
    esac
fi

for command_name in cmake ctest python3; do
    if ! command -v "${command_name}" >/dev/null 2>&1; then
        printf '缺少必要命令：%s\n' "${command_name}" >&2
        exit 1
    fi
done

printf '%s\n' '=== 配置项目 ==='
cmake \
    -S "${project_root}" \
    -B "${build_dir}" \
    -DCMAKE_BUILD_TYPE=Debug

printf '%s\n' '=== 构建项目 ==='
cmake --build "${build_dir}" --parallel

printf '%s\n' '=== 执行完整 CTest 回归 ==='
ctest \
    --test-dir "${build_dir}" \
    --output-on-failure

printf '%s\n' '=== 执行实时 null 设备回环 ==='
python3 \
    "${project_root}/tests/realtime_null_loopback_test.py" \
    "${build_dir}/bin/realtime_audio_receiver" \
    "${build_dir}/bin/realtime_audio_sender"

printf '%s\n' '=== 一键演示验证通过 ==='
