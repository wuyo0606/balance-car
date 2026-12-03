#!/usr/bin/env bash
# 静态守门：大文件 / 构建产物 / 密钥。任何一条命中就让 CI 变红。
set -uo pipefail

fail=0
BASE_SHA="${BASE_SHA:-}"
HEAD_SHA="${HEAD_SHA:-}"

note() { echo "::error::$1"; fail=1; }

# ---- 1. 仓库里已经存在的超大文件（不看 diff，历史里也要抓出来）----
while IFS= read -r f; do
  [ -f "$f" ] || continue
  size=$(wc -c <"$f" | tr -d ' ')
  if [ "$size" -gt 5242880 ]; then
    note "$f 有 $((size / 1024 / 1024))MB，超过 5MB 上限。构建产物请写进 .gitignore。"
  fi
done < <(git ls-files)

# ---- 2. 不该进仓库的二进制 ----
# .axf 是 Keil MDK 的可执行输出（相当于 .elf），同样不能提交。
while IFS= read -r f; do
  case "$f" in
    *.o|*.elf|*.axf|*.bin|*.hex|*.map)
      note "$f 是构建产物，不该提交。执行：git rm --cached \"$f\""
      ;;
  esac
done < <(git ls-files)

# ---- 3. 密钥扫描（只看本次改动）----
DIFF=""
if [ -n "$BASE_SHA" ] && [ -n "$HEAD_SHA" ] && [ "$BASE_SHA" != "0000000000000000000000000000000000000000" ]; then
  DIFF=$(git diff "$BASE_SHA...$HEAD_SHA" -- . 2>/dev/null || true)
fi
if [ -z "$DIFF" ]; then
  DIFF=$(git show --format= --no-color HEAD 2>/dev/null || true)
fi

if printf '%s' "$DIFF" | grep -nE '^\+[^+].*(AKIA[0-9A-Z]{16}|ghp_[A-Za-z0-9]{36}|github_pat_[A-Za-z0-9_]{20,}|sk-[A-Za-z0-9]{20,}|BEGIN (RSA|OPENSSH|EC|PRIVATE) PRIVATE KEY)' >/tmp/hits.txt; then
  while IFS= read -r line; do
    echo "::error::疑似密钥被提交：$line"
  done </tmp/hits.txt
  fail=1
fi

if [ "$fail" -ne 0 ]; then
  echo ""
  echo "静态检查没通过。改完再推，别用 --no-verify 绕过（绕过会被这里抓到）。"
  exit 1
fi
echo "静态检查通过。"
