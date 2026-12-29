#!/usr/bin/env sh
set -eu
ROOT=$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)
cd "$ROOT"
: "${CXX:=clang++}"
command -v "$CXX" >/dev/null 2>&1 || { echo "Missing C++ compiler: $CXX" >&2; exit 2; }
command -v curl >/dev/null 2>&1 || { echo "curl is required to verify the official LLVM release" >&2; exit 2; }
latest=$(curl -fsSL --max-time 20 https://api.github.com/repos/llvm/llvm-project/releases/latest | sed -n 's/.*"tag_name"[[:space:]]*:[[:space:]]*"llvmorg-\([0-9.]*\)".*/\1/p' | head -n 1)
actual=$($CXX --version | sed -n 's/.*clang version \([0-9.]*\).*/\1/p' | head -n 1)
[ -n "$latest" ] || { echo "Official LLVM release channel unavailable. Build stopped before compilation." >&2; exit 2; }
[ "$actual" = "$latest" ] || { echo "Compiler $actual does not match official LLVM $latest. Build stopped before compilation." >&2; exit 2; }
make -B CXX="$CXX"
echo "Local test binary: $ROOT/zfm. Use ci-cd.ps1 for distribution packages."
