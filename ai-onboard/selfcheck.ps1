# \awa/ · AI 环境自检（PowerShell 版，只读，不改任何东西）
# 用法：  powershell -ExecutionPolicy Bypass -File ai-onboard\selfcheck.ps1
# 在仓库根目录跑。

$ErrorActionPreference = 'Continue'
$script:pass = 0; $script:fail = 0; $script:warn = 0

function Ok($m)   { Write-Host "  [OK]   $m"; $script:pass++ }
function Bad($m)  { Write-Host "  [FAIL] $m" -ForegroundColor Red; $script:fail++ }
function Note($m) { Write-Host "  [!!]   $m" -ForegroundColor Yellow; $script:warn++ }
function Hint($m) { Write-Host "         -> $m" }

Write-Host "=============================================="
Write-Host " \awa/ · 环境自检 (PowerShell)"
Write-Host "=============================================="

# 1. git
Write-Host "`n1) Git"
$git = Get-Command git -ErrorAction SilentlyContinue
if ($git) { Ok "git 已安装：$((& git --version) 2>&1)" }
else {
  Bad "没装 git 或不在 PATH"
  Hint "winget install --id Git.Git -e   /   https://git-scm.com/download/win"
}

# 2. 仓库
Write-Host "`n2) 当前位置"
$root = (& git rev-parse --show-toplevel 2>$null)
if ($LASTEXITCODE -eq 0 -and $root) {
  Ok "在 Git 仓库里：$root"
  if ((Test-Path "$root\AGENTS.md") -and (Test-Path "$root\scripts\ship.sh")) {
    Ok "看起来就是 \awa/ 仓库"
  } else {
    Bad "这里不像 \awa/ 仓库（缺 AGENTS.md 或 scripts\ship.sh）"
    Hint "cd 到仓库根目录；没 clone 就先 git clone https://github.com/wuyo0606/balance-car.git"
  }
} else {
  Bad "当前目录不是 Git 仓库"
  Hint "cd 到仓库根目录再跑"
}

# 3. 远端
Write-Host "`n3) 远端地址"
$remote = (& git remote get-url origin 2>$null)
if ($remote) {
  Ok "origin = $remote"
  if ($remote -match 'balance-car') { Ok "地址指向 balance-car" } else { Note "地址里没有 balance-car，确认一下" }
} else {
  Bad "没有 origin 远端"
  Hint "git remote add origin https://github.com/wuyo0606/balance-car.git"
}

# 4. 身份
Write-Host "`n4) 提交身份"
$name = (& git config user.name 2>$null)
$mail = (& git config user.email 2>$null)
if ($name -and $mail) { Ok "user.name=$name  user.email=$mail" }
else {
  Bad "提交身份没配全（name='$name' email='$mail'）"
  Hint 'git config --global user.name "你的名字"'
  Hint 'git config --global user.email "你的邮箱"'
}

# 5. 分支与工作区
Write-Host "`n5) 分支与工作区"
$br = (& git symbolic-ref --short HEAD 2>$null)
if (-not $br) { $br = '(detached)' }
Ok "当前分支：$br"
if ($br -eq 'main') { Note "你在 main 上——不要直接提交，用 ship.sh" }
$dirty = @(& git status --porcelain 2>$null | Where-Object { $_ })
if ($dirty.Count -eq 0) { Ok "工作区干净" } else { Note "工作区有 $($dirty.Count) 个未提交改动（正常）" }

# 6. 关键文件
Write-Host "`n6) 工具链文件"
foreach ($f in @('scripts\ship.sh','.github\scripts\build.sh','.github\scripts\guard.sh','.github\scripts\ai_review.py')) {
  if (Test-Path $f) { Ok "存在 $f" } else { Bad "缺 $f"; Hint "仓库不完整，重新 clone" }
}

# 7. 网络
Write-Host "`n7) 能不能连上 GitHub（最多等 20 秒）"
if ($remote) {
  $env:GIT_TERMINAL_PROMPT = '0'
  $out = ''
  foreach ($i in 1..2) {
    $out = (& git ls-remote --heads origin 2>&1 | Out-String)
    if ($out -match 'main') { break }
    if ($i -lt 2) { Write-Host "         第 $i 次没通，重试……" }
  }
  if ($out -match 'main') { Ok "连得上，能看到远端分支" }
  else {
    Bad "连不上或读不到远端"
    Hint "这台机器 github.com 经常 2~10 秒才响应，重试一次通常就好"
    Hint "还不行就检查网络/代理，或让队友把仓库拷给你"
    $first = ($out.Trim() -split "`n" | Select-Object -First 2) -join ' / '
    Hint ("原始输出：" + $first)
  }
} else { Note "没有 origin，跳过" }

# 8. gh
Write-Host "`n8) GitHub CLI（可选）"
$gh = Get-Command gh -ErrorAction SilentlyContinue
if (-not $gh -and (Test-Path 'C:\Program Files\GitHub CLI\gh.exe')) { $gh = Get-Command 'C:\Program Files\GitHub CLI\gh.exe' }
if ($gh) {
  Ok "gh 已安装"
  & $gh.Source auth status *> $null
  if ($LASTEXITCODE -eq 0) { Ok "gh 已登录" }
  else { Note "gh 装了但没登录——ship.sh 会给手动开 PR 的链接，照样能上传"; Hint "gh auth login" }
} else {
  Note "没装 gh：ship.sh 会给手动开 PR 的链接，不影响上传"
}

# 汇总
Write-Host "`n=============================================="
Write-Host (" 结果：{0} OK / {1} FAIL / {2} 提示" -f $script:pass, $script:fail, $script:warn)
Write-Host "=============================================="
if ($script:fail -eq 0) {
  Write-Host "`n 可以用。第一次改动就这样上传："
  Write-Host "`n     bash scripts/ship.sh `"fix: 一句话说清改了什么`""
  Write-Host "`n 推完等 30 秒，去 PR 页面看 guard / build / review 三个检查。"
  Write-Host " 全绿之后等人合并，你的活儿就到这儿。"
} else {
  Write-Host "`n 先把上面的 FAIL 修掉再来。修不了的把这段输出贴给队友。"
}
