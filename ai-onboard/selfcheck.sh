#!/usr/bin/env bash
# \awa/ · AI 环境自检（只读，不改文件、不提交、不推送）
# 用法:  bash ai-onboard/selfcheck.sh
# 在仓库根目录跑。任何一项 FAIL 都会告诉你该敲什么命令修。

pass=0; fail=0; warn=0
ok()   { printf '  [OK]   %s\n' "$1"; pass=$((pass+1)); }
bad()  { printf '  [FAIL] %s\n' "$1"; fail=$((fail+1)); }
note() { printf '  [!!]   %s\n' "$1"; warn=$((warn+1)); }
hint() { printf '         → %s\n' "$1"; }

echo "=============================================="
echo " \awa/ · 环境自检"
echo "=============================================="
echo

# ---------- 1. bash ----------
echo "1) 运行环境"
if [ -n "${BASH_VERSION:-}" ]; then ok "bash 可用：$BASH_VERSION"; else bad "不是 bash 环境"; hint "Windows 请用 Git Bash 打开终端"; fi

# ---------- 2. git ----------
echo
echo "2) Git"
if command -v git >/dev/null 2>&1; then
  ok "git 已安装：$(git --version 2>/dev/null)"
else
  bad "没装 git 或不在 PATH"
  hint "Windows: winget install --id Git.Git -e   /   https://git-scm.com/download/win"
fi

# ---------- 3. 在仓库里 ----------
echo
echo "3) 当前位置"
ROOT="$(git rev-parse --show-toplevel 2>/dev/null)"
if [ -n "$ROOT" ]; then
  ok "在 Git 仓库里：$ROOT"
  if [ -f "$ROOT/AGENTS.md" ] && [ -f "$ROOT/scripts/ship.sh" ]; then
    ok "看起来就是 \awa/ 仓库（AGENTS.md + scripts/ship.sh 都在）"
  else
    bad "这里不像 \awa/ 仓库（缺 AGENTS.md 或 scripts/ship.sh）"
    hint "cd 到仓库根目录再跑；没 clone 就先 git clone https://github.com/wuyo0606/balance-car.git"
  fi
else
  bad "当前目录不是 Git 仓库"
  hint "cd 到仓库根目录再跑"
fi

# ---------- 4. remote ----------
echo
echo "4) 远端地址"
REMOTE="$(git remote get-url origin 2>/dev/null)"
if [ -n "$REMOTE" ]; then
  ok "origin = $REMOTE"
  case "$REMOTE" in
    *balance-car*) ok "地址指向 balance-car" ;;
    *) note "地址里没有 balance-car，确认一下是不是这个仓库" ;;
  esac
else
  bad "没有 origin 远端"
  hint "git remote add origin https://github.com/wuyo0606/balance-car.git"
fi

# ---------- 5. 身份 ----------
echo
echo "5) 提交身份"
NAME="$(git config user.name 2>/dev/null)"
MAIL="$(git config user.email 2>/dev/null)"
if [ -n "$NAME" ] && [ -n "$MAIL" ]; then
  ok "user.name=$NAME  user.email=$MAIL"
else
  bad "提交身份没配全（name='$NAME' email='$MAIL'）"
  hint 'git config --global user.name "你的名字"'
  hint 'git config --global user.email "你的邮箱"'
fi

# ---------- 6. 分支与工作区 ----------
echo
echo "6) 分支与工作区"
BR="$(git symbolic-ref --short HEAD 2>/dev/null || echo '(detached)')"
ok "当前分支：$BR"
if [ "$BR" = "main" ]; then
  note "你在 main 上——不要在这里直接提交，用 ship.sh 它会自动开分支"
fi
DIRTY="$(git status --porcelain 2>/dev/null | wc -l | tr -d ' ')"
if [ "$DIRTY" = "0" ]; then ok "工作区干净"; else note "工作区有 $DIRTY 个未提交的改动（正常，只要是你改的）"; fi

# ---------- 7. 关键文件 ----------
echo
echo "7) 工具链文件"
for f in scripts/ship.sh .github/scripts/build.sh .github/scripts/guard.sh .github/scripts/ai_review.py; do
  if [ -f "$f" ]; then ok "存在 $f"; else bad "缺 $f"; hint "仓库不完整，重新 clone"; fi
done

# ---------- 8. 网络 ----------
echo
echo "8) 能不能连上 GitHub（最多等 20 秒）"
if [ -n "$REMOTE" ]; then
  OUT=""
  i=1
  while [ $i -le 2 ]; do
    OUT="$(GIT_TERMINAL_PROMPT=0 git ls-remote --heads origin 2>&1 | head -5)"
    printf '%s' "$OUT" | grep -q "main" && break
    [ $i -lt 2 ] && printf '         第 %d 次没通，重试……\n' "$i"
    i=$((i+1))
  done
  if printf '%s' "$OUT" | grep -q "main"; then
    ok "连得上，能看到远端分支"
  else
    bad "连不上或读不到远端（已试 2 次）"
    hint "这台机器 github.com 经常 2~10 秒才响应，隔一会儿再试一次通常就好"
    hint "还不行：检查网络/代理，或让队友把仓库拷给你"
    printf '         原始输出: %s\n' "$(printf '%s' "$OUT" | head -2)"
  fi
else
  note "没有 origin，跳过网络检查"
fi

# ---------- 9. gh（可选） ----------
echo
echo "9) GitHub CLI（可选，没有也能用）"
GH=""
if command -v gh >/dev/null 2>&1; then
  GH="gh"
elif [ -x "/c/Program Files/GitHub CLI/gh.exe" ]; then
  GH="/c/Program Files/GitHub CLI/gh.exe"
fi
if [ -n "$GH" ]; then
  ok "gh 已安装：$("$GH" --version 2>/dev/null | head -1)"
  if "$GH" auth status >/dev/null 2>&1; then
    ok "gh 已登录"
  else
    note "gh 装了但没登录——ship.sh 会打印手动开 PR 的链接，照样能上传"
    hint "想自动开 PR：gh auth login"
  fi
else
  note "没装 gh：ship.sh 会给你一个手动开 PR 的链接，不影响上传"
fi

# ---------- 10. 构建入口 ----------
echo
echo "10) 构建方式（CI 会用它）"
if grep -q "platformio\|pio run" .github/scripts/build.sh 2>/dev/null; then ok "build.sh 里有 PlatformIO 路径"
elif grep -q "make" .github/scripts/build.sh 2>/dev/null; then ok "build.sh 里有 make 路径"
elif grep -q "cmake" .github/scripts/build.sh 2>/dev/null; then ok "build.sh 里有 cmake 路径"
else note "没识别出构建方式——CI 的 build 检查可能一直失败，需要队里补 .github/scripts/build.sh"; fi

# ---------- 汇总 ----------
echo
echo "=============================================="
printf ' 结果：%d OK / %d FAIL / %d 提示\n' "$pass" "$fail" "$warn"
echo "=============================================="
if [ "$fail" -eq 0 ]; then
  echo
  echo " 可以用。第一次改动就这样上传："
  echo
  echo '     bash scripts/ship.sh "fix: 一句话说清改了什么"'
  echo
  echo " 推完等 30 秒，去 PR 页面看 guard / build / review 三个检查。"
  echo " 全绿之后等人合并，你的活儿就到这儿。"
else
  echo
  echo " 先把上面的 FAIL 修掉再来。修不了的把这段输出贴给队友。"
fi
echo
