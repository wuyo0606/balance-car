# \awa/ · AI 协作手册

> 给队里**每一个人**看的，包括不写代码的人。读完你会知道：代码怎么进 GitHub、谁来看、出问题怎么办。
>
> 队名：**\awa/**（GitHub 仓库名只能是英文字母数字，所以仓库 id 叫 `balance-car`，队名显示在仓库描述里）
>
> 队里用 **WorkBuddy** 和 **DSH** 写代码，两个都接好了，见第 4 节。
>
> 仓库地址：<https://github.com/wuyo0606/balance-car>


---

## 0. 三十秒版

三个人都用 AI 写代码。如果各写各的往 `main` 上推，第一天仓库就会冲突三次，第二天没人知道哪行是谁的。

所以我们只定了一条规则：

```
AI 写代码  →  一条命令上传  →  自动开 PR  →  人 + AI 各看一眼  →  合并
                                                    ↑
                                          到这一步为止，永不自动合
```

**没有"AI 直接改主干"这条路。** 不是不信 AI，是比赛期间一次错误合并的代价是半天定位时间，
而看一个 PR 只要 30 秒。

---

## 0.5 开始之前：先自己确认三件事

> **这一节每个队友自己做，别等队长。队长装不了你电脑上的东西，也不知道你有没有账号。**

### ① 你有没有 GitHub 账号

打开 <https://github.com>，看右上角是不是你的头像。

| 你的情况 | 怎么做 |
|---|---|
| 有头像 | 点右上角头像看你的**用户名**（`github.com/` 后面那一串），发给队长 |
| 没有 | 点 **Sign up** 注册：邮箱 → 密码 → 验证码，约 2 分钟 |

> 用户名 ≠ 昵称 ≠ 邮箱。发错了队长邀请不到你，只会一直等。

### ② 你有没有装 Git

打开终端敲：

```bash
git --version
```

- 显示 `git version 2.x.x`（2.20 以上即可）→ 有了，跳到 ③
- 显示"不是内部或外部命令"/`command not found` → **自己装**：

| 系统 | 怎么装 |
|---|---|
| Windows | <https://git-scm.com/download/win>，下载后一路默认（**安装包自带 Git Bash，必须留**） |
| Windows 一行命令 | `winget install --id Git.Git -e` |
| macOS | `brew install git` |

### ③ 装完自己验一遍

```bash
git --version                  # 要有版本号
bash --version                 # 要有版本号（Windows 用 Git Bash 敲）
git config --global user.name  # 空的话，按第 2.0 节配一次
```

三项都出东西了，再把用户名发给队长。**这三步没做完就去找队长，队长也只能让你重来一遍。**

### ④ 队长收到用户名之后（给队长看）

1. 打开 <https://github.com/wuyo0606/balance-car/settings/access> → **Add people**
2. 输入队友用户名 → 选 **Write** 权限 → 发送邀请
3. 队友在**邮箱**里点接受（GitHub 会发一封 "You've been invited to collaborate"）

队友第一次上传时，GitHub 会弹浏览器让你授权登录一次，点同意就好。

---

## 1. 你要做什么（按角色）

| 你是谁 | 你做的事 | 频率 |
|---|---|---|
| 仓库管理员（一人） | 建仓库、开分支保护、合并 PR、处理冲突 | 开头一次 + 每次合并 |
| 所有人 | 改了代码 → 跑 `bash scripts/ship.sh "fix: 一句话"` | 每次改完 |
| AI（WorkBuddy / DSH） | 写代码、写 PR 描述、读别人的 diff、出一致性报告 | 每次对话 |

**一句话给 AI**：改完执行 `bash scripts/ship.sh "<类型: 一句话>"`，别自己 `git push`。

---

## 2. 每天怎么用

### 2.0 先决条件（每人装一次，5 分钟）

| 装什么 | 为什么 | 在哪 |
|---|---|---|
| **Git**（Windows 版自带 Git Bash） | `ship.sh` 是 bash 脚本，靠它跑 | https://git-scm.com/downloads |
| GitHub CLI `gh`（可选） | 装了能**自动开 PR**，不装就手动点链接 | https://cli.github.com |

装完配一次身份（写你自己的名字）：

```bash
git config --global user.name  "你的名字"
git config --global user.email "你的邮箱"
```

验证：在任意目录敲 `bash --version`，有版本号就对了。

### 2.1 你（或你的 AI）改完代码之后

在仓库根目录执行**一条命令**：

```bash
bash scripts/ship.sh "fix: 修正速度环积分饱和判断"
```

它会依次做六件事，任何一步失败就停下并告诉你原因：

| 步 | 做什么 | 失败时 |
|---|---|---|
| 1 | 看有没有改动 | 没改动 → 直接退出，不白开分支 |
| 2 | 你现在在 `main` 上？→ 自动开 `agent/20261203-170856` 这种分支 | 你本来就在自己的分支上 → 不动 |
| 3 | 跑本地编译 | **停**，把编译错误修好再来 |
| 4 | 提交（校验"类型: 一句话"格式，拦密钥和大文件） | 被拦 → 按提示改 |
| 5 | 推到远端 | 报错给人看 |
| 6 | 开 PR（装了 `gh` 就自动开） | 没装 → 它打印一条链接，你点开手动开 |

**提交说明的格式**（就这 6 种前缀，写错了会被拦）：

```
feat:     新功能
fix:      修 bug
refactor: 重构，不改外部行为
test:     只加测试
docs:     只改文档
chore:    杂活（依赖、脚本、配置）
```

> 为什么强制格式：AI 写的东西一眼看不出意图，这个前缀是**人和另一个 AI 判断"这次该不该合"的唯一线索**。

### 2.2 你要合并别人的代码时

1. 打开 PR → 看它自动贴出来的 **PR 描述**（改了什么/为什么/怎么验证的）。
2. 往下看 **AI 审查评论**（五分钟内自动出现，五段：改了什么 / 影响面 / 风险 / 必须修的 / 结论）。
3. 看**文件标签页**的 diff。**这一步不能省**——AI 审查会漏东西，尤其是"能编译但逻辑错"。
4. 全绿再点 Merge。

**只有 PR 描述里的"契约变更"那段出现时，你才必须逐字看。**
引脚定义、通信协议、参数表、寄存器映射——改了这些，别人的代码会静默失效。

### 2.3 两个人同时改了同一个文件

GitHub 会自动把第二个 PR 标成 **Conflicts**。处理方式：

```bash
git checkout main && git pull
git checkout <你的分支>
git merge main          # 冲突会在终端标出来
# 手工解决 → 编译通过 → 再跑一次 ship.sh
```

**不要让 AI 自动解冲突。** "两个分支改了同一行"是语义问题，不是文本问题。
AI 会合出一个语法对、逻辑打架的版本，而且不会告诉你它打架了。

---

## 3. 两条铁律（违反一定出事）

### 铁律一：一个 PR 只做一件事

```
❌ 修 bug 的时候顺手重构了三个文件
❌ 改配置的时候顺手格式化了整个目录
✅ 一个 PR = 一个能一句话说清的理由
```

第二条最容易犯，也是 AI 制造的 diff 噪音第一名：**格式化没改过的文件，会让另一个 AI 的审查完全失效**（它看到的 diff 里 90% 是空格变动）。

### 铁律二：不直推 main、不 force push

- 直推 `main` 会被 pre-commit 拦下来。
- `git push --force` 到 `main` 或别人正在用的分支会被分支保护拦下来。
- **万一你真要紧急救场**：`ALLOW_MAIN=1 git commit ...` 可以绕过钩子，但之后记得告诉全队。

---

## 4. 让 AI 自动照做（一次配置，永久生效）

Agent 不会"记住"你说的话，它只读**仓库里的文件**。这些文件已经准备好了：

| 你用的工具 | 它自动读的文件 | 状态 |
|---|---|---|
| **WorkBuddy**（腾讯 CodeBuddy 系列） | `.codebuddy/rules/*.md` | ✅ 已放好 `team.md` |
| **DSH** | `AGENTS.md`（仓库根目录） | ✅ 已放好 |
| Claude Code | `CLAUDE.md` | ✅ 已放好 |
| Cursor | `.cursor/rules/*.mdc` | ✅ 已放好 |
| GitHub Copilot | `.github/copilot-instructions.md` | ✅ 已放好 |

它们都指向同一份 **`AGENTS.md`**（真正的规则）。所以：

- **规则要改，只改 `AGENTS.md` 一处**，别去改那五份入口文件。
- 新来的队友，装好工具、clone 下来，什么都不用配，规则自动生效。

### 4.0 先把「给 AI 的开工包」丢给它

`ai-onboard/` 是**专门写给 AI 看的**（不是给人看的）：三条铁律、命令卡、自检脚本、真踩过的坑。

新接一个 AI 时，让它先读 `ai-onboard/README.md`，再跑一次自检：

```bash
bash ai-onboard/selfcheck.sh        # PowerShell: powershell -File ai-onboard\selfcheck.ps1
```

它会打印 `16 OK / 0 FAIL` 这样的结果，缺什么当场告诉你。配套的 `另一个AI的说明包.zip`
就是这个目录 + `AGENTS.md`，解压后可以直接丢给别的 AI。

### 4.1 在 WorkBuddy 里

打开仓库目录，`.codebuddy/rules/team.md` 会自动加载。然后直接说：

> 「把 `BalanceCar/control.c` 里的积分限幅改成 ±400，改完按规矩上传」

它就会：读规则 → 改代码 → 跑 `scripts/ship.sh "fix: ..."` → 开 PR。

**首次可能不熟，就多说半句**：「改完执行 `bash scripts/ship.sh \"fix: 一句话\"`，不要自己 push 到 main」。

### 4.2 在 DSH 里

同样，`AGENTS.md` 自动读。可以更省事：

> 「改完 ship」

### 4.3 如果你想用一个"专门负责整理"的独立 agent

`docs/AGENT-LOOP.md` 里有一份**执行契约**（可以直接粘给任何 agent）：
一个任务做完 → 跑 ship.sh → 报出 PR 链接和改动的文件 → 等下一次指令。
同一时间只开 **一个** agent 干活，不要三个同时改一个仓库，那是在制造冲突。

---

## 5. 仓库已经建好了（核对用）

**仓库地址：<https://github.com/wuyo0606/balance-car>** —— 公开库，`main` 已开分支保护。

已经做过的三件事（不用重做）：

1. ✅ 建仓库（公开库 → Actions 免费不限量）
2. ✅ 把本套件推到根目录
3. ✅ 开分支保护：`main` 必须走 PR、三个检查全绿才能合、禁 force push、禁删除

**还差两件事，队长各做一次：**

1. **加队友**：队友先注册 GitHub，把用户名发给你 → 你在仓库 `Settings → Collaborators` 里添加 → 队友接受邀请邮件。
2. **配 AI 审查的 key**（可选，但不配就没有 AI 意见）：
   去 <https://open.bigmodel.cn> 注册拿免费 key → 仓库 `Settings → Secrets and variables → Actions`
   → `New repository secret` → 名字填 `AI_KEY` → 值粘贴 key。见 `docs/SETUP.md` 第三节。

> 第 3 步别跳过。前面所有设计（ship.sh 开分支、pre-commit 拦 main）都建立在"main 推不上去"之上；
> 分支保护一关，等于全部失效。


---

## 6. 出错了，查这里

| 你看到的 | 意思 | 怎么办 |
|---|---|---|
| `工作区没有改动，没有东西可上传。` | 没改东西 | 正常，啥也不用做 |
| `本地编译未通过，已停止上传。` | 编译失败 | 把报错贴给 AI 修，修完再跑 |
| `提交说明格式不对` | 前缀写错了 | 只用 `feat:` `fix:` `refactor:` `test:` `docs:` `chore:` |
| `含禁止提交的构建产物` | 提交了 `.o/.elf/.bin/.hex/.map` | `git rm --cached <文件>`，检查 `.gitignore` |
| `疑似密钥` | 代码里有 token/密码 | 删掉，改用 `.env`（已在 `.gitignore`） |
| `你在 main 上直接提交` | 绕过 ship.sh 了 | 取消本次提交，改用 ship.sh |
| `未识别出构建方式` | `build.sh` 不认识你的框架 | 改 `.github/scripts/build.sh`，加上你的编译命令 |
| `已推到分支，但没装 gh` | 没装 GitHub CLI | 点它给的链接手动开 PR，或者装 `gh` |
| CI 红但本地能过 | 依赖版本/环境差异 | 看 Actions 日志，把缺的依赖补进 `build.sh` |
| AI 审查超时/报错 | 免费模型被限流 | 不影响合并，人看清楚再合 |

---

## 7. 为什么这么设计（给好奇的人）

**为什么不让 AI 自动合并？**

1. 比赛代码的验证闭环不在仓库里。编译过 ≠ 上车能跑。这个判断只能由做测试的人给。
2. 冲突是语义问题。AI 合出来的东西"看着对"最危险，因为它不会告诉你它猜了。
3. 连 GitHub 自己的 Copilot coding agent 都设计成只开 PR、不自动创建也不合并。
4. 成本不对称：自动合并省下 5 分钟，合错一次赔半天。

**为什么 AI 审查代替不了人？**

整个队都是 AI 写代码，意味着队里没有"能靠读代码兜底"的人。AI 审查能抓**一致性**问题
（两个文件实现了同一个函数、A 改了接口 B 没跟着改、偷偷改了协议），
但抓不了**正确性**。所以流程是：AI 查一致性 + 编译 + 上车实测，三样都要。

**为什么"自动上传"只到分支？**

因为真正需要自动化的不是"合并"，是"别让改动散落在三台电脑上找不到"。
一条命令就能把今天的活变成一个有描述的 PR，这个已经解决了 90% 的协作痛点。

---

## 8. 文件地图

```
AGENTS.md                       ← 唯一规则源，改规则只改这里
START-HERE.md                   ← 本文件
edc_can/README.md               ← 电赛罐端统一框架说明（写题目先读它，另有 PROMPT-AI.md 给队友 AI）
README.md                       ← 技术版快速开始
CLAUDE.md  .cursor/rules/       ← 各工具的自动入口（薄壳，指向 AGENTS.md）
.codebuddy/rules/team.md        ← WorkBuddy 的自动入口（薄壳）

scripts/ship.sh                 ← 一条命令上传（核心）
hooks/pre-commit                ← 拦：main 直提 / 密钥 / 大文件

.github/workflows/ci.yml        ← 守卫 + 编译
.github/workflows/ai-review.yml ← PR 自动审查
.github/scripts/ai_review.py    ← 审查逻辑（零依赖，改 prompt 在这里）
.github/scripts/build.sh        ← 编译入口（认平台，不认识就改它）
.github/scripts/guard.sh        ← 禁止文件 / 密钥扫描

docs/SETUP.md                   ← 20 分钟配置 + 分支保护清单 + 排错
docs/AGENT-LOOP.md              ← 外部 agent 执行契约 + 各工具接入
```

---

## 9. 现实预期

- **会**：每个人改完一条命令上传、每个 PR 有描述和自动审查、别人的改动一眼能看、冲突早暴露。
- **不会**：AI 帮你决定该合哪个、AI 帮你判断"这段控制逻辑对不对"、AI 建议删代码。
- **不会**：完全无人值守。每天你会花 10-15 分钟看两个 PR 然后点合并。这 10 分钟是省不掉的，
  省掉它的代价是某一晚没人发现主干被改坏了，第二天要用两小时找回来。
