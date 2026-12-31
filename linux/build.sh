#!/bin/sh
set -eu
ROOT=$(CDPATH= cd -- "$(dirname -- "$0")/.." && pwd)
cd "$ROOT/core"
CC_aarch64_unknown_linux_musl="${CC_aarch64_unknown_linux_musl:-/home/henry/xiaomi-redmi-9a-linux/zyc_clang/bin/clang}" \
CFLAGS_aarch64_unknown_linux_musl="${CFLAGS_aarch64_unknown_linux_musl:---target=aarch64-linux-musl --sysroot=/home/henry/xiaomi-redmi-9a-linux/alpine-rootfs/target-sysroot}" \
CARGO_TARGET_AARCH64_UNKNOWN_LINUX_MUSL_LINKER="${CARGO_TARGET_AARCH64_UNKNOWN_LINUX_MUSL_LINKER:-/home/henry/xiaomi-redmi-9a-linux/zyc_clang/bin/clang}" \
CARGO_TARGET_AARCH64_UNKNOWN_LINUX_MUSL_RUSTFLAGS="${CARGO_TARGET_AARCH64_UNKNOWN_LINUX_MUSL_RUSTFLAGS:--C link-arg=--target=aarch64-linux-musl -C link-arg=--sysroot=/home/henry/xiaomi-redmi-9a-linux/alpine-rootfs/target-sysroot -C link-arg=-fuse-ld=lld}" \
cargo build --release --target aarch64-unknown-linux-musl
echo "Built $ROOT/core/target/aarch64-unknown-linux-musl/release/libmono_core.a"
