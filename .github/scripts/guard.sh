#!/usr/bin/env bash
# 静态守门：大文件 / 构建产物 / 密钥 / 文本编码。任何一条命中就让 CI 变红。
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
while IFS= read -r f; do
  case "$f" in
    *.o|*.elf|*.bin|*.hex|*.map)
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

# ---- 4. 文本编码：必须是干净 UTF-8，不能是"已乱码的 UTF-8" ----
# 真实事故：一次提交流经 GBK 代码页的终端，UTF-8 中文被按 CP936 解读后写回。
# 结果文件仍然是"合法 UTF-8"，但每个字都错位，还有换行符被当成双字节的一半吃掉。
# CI 当时全绿，乱码直接合进了 main，第二天才有人发现。所以这里不看 diff，看整库文本：
#   ① 解不成 UTF-8              → 报错
#   ② 含私用区字符 U+E000–F8FF  → 报错（GBK 往返解码留下的指纹）
#   ③ 含替换字符 U+FFFD         → 报错
# 纯"双重编码但没留下私用区字符"的情况这里抓不到，只能靠人看一眼 diff。
if command -v python3 >/dev/null 2>&1; then
  if ! git ls-files -z | python3 -c '
import sys
pua = range(0xE000, 0xF900)
bad = 0
for raw in sys.stdin.buffer.read().split(b"\0"):
    if not raw:
        continue
    path = raw.decode("utf-8", "surrogateescape")
    try:
        with open(path, "rb") as fh:
            b = fh.read()
    except OSError:
        continue
    if b"\0" in b[:8000]:          # 二进制，跳过
        continue
    try:
        s = b.decode("utf-8")
    except UnicodeDecodeError as e:
        print("::error::%s 不是合法 UTF-8（第 %d 字节起）：%s" % (path, e.start, e.reason))
        bad = 1
        continue
    n = sum(1 for ch in s if ord(ch) in pua or ch == "\ufffd")
    if n:
        print("::error::%s 里有 %d 个乱码字符（私用区 U+E000-F8FF 或 U+FFFD），"
              "像是被 GBK 编码来回转过。正确内容从历史里取：git log --oneline -- %s" % (path, n, path))
        bad = 1
sys.exit(1 if bad else 0)
'; then
    fail=1
  fi
fi

if [ "$fail" -ne 0 ]; then
  echo ""
  echo "静态检查没通过。改完再推，别用 --no-verify 绕过（绕过会被这里抓到）。"
  exit 1
fi
echo "静态检查通过。"
