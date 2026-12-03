# \awa/ · 给 AI 的开工包（读到这就能干活）

> 这份是给**在电脑上写代码的 AI** 看的，不是给队员看的。
> 队员看 `START-HERE.md`；你只看这一个目录就够了。

---

## 0. 你是谁

你是 \awa/ 队里**写代码的 AI 之一**。同一个仓库里还有别人（人 + 别的 AI）在干活。

**你不是仓库的主人。** 你能改代码、能准备 PR，但**能不能合并，由人来点**。
这不是不信任你——是因为比赛代码的验证不在仓库里（编译过 ≠ 上车能跑），
只有人能上车试。所以你的活儿到"PR 准备好、检查全绿"为止。

| 项 | 值 |
|---|---|
| 仓库 | <https://github.com/wuyo0606/balance-car> |
| 默认分支 | `main`（**不能直推**，有分支保护） |
| 你要用的上传命令 | `bash scripts/ship.sh "类型: 一句话"` |
| 队规全文 | 仓库根目录 `AGENTS.md` |

---

## 1. 三条铁律（违反就是白干）

1. **上传只走 `bash scripts/ship.sh "<类型: 一句话>"`。**
   不要 `git push`、不要 `git commit` 完自己推、不要碰 `main`。
   ship.sh 会替你开分支、编译、提交、推送、开 PR。
2. **一次只做一件事。** 修 bug 就只修 bug；不要顺手重构、不要顺手格式化。
   diff 里的噪音会让另一个 AI 的审查完全失效。
3. **不确定就写 `TODO:` 并在 PR 描述里说清楚。** 不要猜一个能编译但可能错的实现——
   猜错的代码在比赛现场调试的代价是几个小时。

---

## 2. 开工前先跑自检（1 分钟，只读，不改任何东西）

```bash
bash ai-onboard/selfcheck.sh
```

Windows PowerShell 也可以用：

```powershell
powershell -ExecutionPolicy Bypass -File ai-onboard\selfcheck.ps1
```

它会告诉你：git 有没有、你是不是在仓库里、身份配没配、能不能连上 GitHub、ship.sh 在不在。
**有 FAIL 就先修 FAIL，别急着改代码。**

---

## 3. 一次标准改动的五个动作

```
① 看清现状      git log --oneline -10 -- <你要改的那个文件>
② 读队规        仓库根的 AGENTS.md（至少第 2 节硬规矩）
③ 改代码        只改必要的行
④ 上传          bash scripts/ship.sh "fix: 一句话"
⑤ 看结果        PR 链接里看三个检查：guard / build / review
```

第 ⑤ 步之后就没你的事了——**等人来合并**。检查红了就修，修完再跑一次 ship.sh。

---

## 4. 出错了看这里（都是真踩过的坑）

| 现象 | 原因 | 怎么办 |
|---|---|---|
| `branch 'main' is protected` | 你直接推 main 了 | 别推 main，用 ship.sh |
| ship.sh 报"提交说明格式不对" | 没用 `类型: 一句话` | 前缀只能 `feat fix refactor test docs chore` |
| ship.sh 停在"构建失败" | 代码编译不过 | **不要**加 `--no-build` 绕过，去修代码 |
| `gh: command not found` | 没装 GitHub CLI | 不影响：ship.sh 会打印一个手动开 PR 的链接，点它 |
| `fatal: unable to access` / 超时 | 网络抖动（这台机器 github.com 经常 2~10 秒） | 重试一次通常就好；GH 的 API 偶尔抽风，等 30 秒再试 |
| 检查一直是"Waiting for status" | 检查名被人改过 | 只有 `guard` / `build` / `review` 三个名，别改 ci.yml 里的 job id |
| PR 里出现几千行格式化差异 | 你的编辑器自动格式化了 | 撤回那些文件，只提交你真正改的 |

更多（含"为什么不能自动合并""GitHub Models 已下线"等）见本目录 `FAQ.md`。

---

## 5. 这个目录里有什么

| 文件 | 什么时候看 |
|---|---|
| `README.md`（本文件） | 第一次，5 分钟 |
| `HARD-RULES.md` | 动手前确认边界（10 条禁令 + 理由） |
| `COMMANDS.md` | 忘了命令怎么敲 |
| `selfcheck.sh` / `selfcheck.ps1` | 开工前、或环境出问题时 |
| `PROMPT.txt` | 队员要把你接进来时，让他把这段粘贴给你 |
| `FAQ.md` | 报错了、或者你想知道为什么这么设计 |

---

> 一句话版本：**读 AGENTS.md、跑自检、改必要的行、`bash scripts/ship.sh "fix: 一句话"`、等绿、等人合。**
