#!/bin/sh
# 用 rustc 核对 demo 里与独占规则有关的判断。
#
#   *_ok.rs      预期编译通过；有 main 的还会运行并打印输出
#   *_reject.rs  预期编译失败；打印 rustc 给出的第一条错误
#
# 用法：sh run.sh
# 退出码：全部符合预期为 0，否则为 1。
set -u
cd "$(dirname "$0")"
out="$(mktemp -d)"
trap 'rm -rf "$out"' EXIT
status=0

for f in *_ok.rs; do
  name="${f%.rs}"
  if grep -q '^fn main' "$f"; then
    kind=bin
  else
    kind=lib
  fi
  if rustc --edition 2021 --crate-type "$kind" -A warnings -o "$out/$name" "$f" 2>"$out/$name.err"; then
    echo "PASS  $f  (编译通过)"
    if [ "$kind" = bin ]; then
      "$out/$name" | sed 's/^/        /'
    fi
  else
    echo "FAIL  $f  (预期通过，实际失败)"
    sed 's/^/        /' "$out/$name.err"
    status=1
  fi
done

for f in *_reject.rs; do
  name="${f%.rs}"
  if rustc --edition 2021 --crate-type lib -A warnings -o "$out/$name" "$f" 2>"$out/$name.err"; then
    echo "FAIL  $f  (预期失败，实际通过)"
    status=1
  else
    echo "PASS  $f  ($(grep -m1 '^error' "$out/$name.err"))"
  fi
done

exit $status
