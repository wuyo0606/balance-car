# 常见疑问与真实报错（都在这台机器上真踩过）

---

## A. 设计相关

### A1. 为什么 AI 不能自己合并 PR？

因为合并不需要聪明，需要**能承担后果的人**。三个理由：

1. **验证闭环不在仓库里。** 编译通过只说明语法对。代码能不能在车上跑、参数会不会打架，
   要上车试——只有人能试。
2. **冲突是语义问题。** 两个 AI 各写了一个滤波函数，合并时语法完全合法，运行时两套参数
   互相覆盖。Git 不会报错，检查不会报错，等比赛现场才发现。
3. **代价不对称。** 人看一个 PR 30 秒；一次错误合并导致的现场定位要半天。

GitHub 官方给自家 AI 定的规矩也是这样：只开 PR，不自动创建/合并。

### A2. 为什么上传一定要走 ship.sh，不能直接 push？

ship.sh 做的是"把六件事一次做对"：开分支、本地编译、提交说明校验、推送、开 PR。
手工 push 迟早会漏掉其中一步——最常见的是"忘了开分支直接推 main"和"编译没过就推"。
它不是限制你，是把容易忘的事固定下来。

### A3. 为什么要开"必需状态检查"？三个检查各管什么？

| 检查 | 管什么 | 红了意味着 |
|---|---|---|
| `guard` | 体积、禁用后缀、密钥正则 | 提交了产物/大文件/密钥 |
| `build` | 自动识别 pio/make/cmake/py 并编译 | 代码编不过 |
| `review` | AI 看 diff 并留一条评论 | 只有 AI 挂掉才红；**有意见不红** |

注意最后一行：`review` 挂掉不等于代码有问题，只说明 AI 没跑成。看评论里的原因。

---

## B. 真实报错

### B1. `JSONDecodeError: Expecting value: line 1 column 1 (char 0)`

AI 审查调用模型失败。**根因（2026 年已确认）**：GitHub Models 于 2026-07-30 全面下线，
旧的 `https://models.github.ai/inference` 现在返回字符串 `OK`（HTTP 200）而不是 JSON。

现在脚本已改成服务商中立的 OpenAI 兼容格式。如果还看到这个错，检查 `AI_ENDPOINT` 是不是又指回
GitHub Models 了。

### B2. PR 里 AI 评论写"AI 审查还没启用"

仓库没配 `AI_KEY` secret。这不影响任何东西——guard 和 build 照常拦人。
要启用：去 <https://open.bigmodel.cn> 注册拿免费 key，加到 `Settings → Secrets and variables → Actions`，
名字必须是 `AI_KEY`。

### B3. 检查一直卡在 "Expected — Waiting for status to be reported"

必需检查的名字和实际跑出来的名字不一致。**这三个名字只能是**：

```
guard    build    review
```

如果有人给 ci.yml 的 job 加了中文 `name:`，通过 API 设置保护时中文会被编码成 `????`，
于是保护在等一个永远不存在的检查，PR 就永久卡住。**不要改 job 的 id，也不要加中文 name。**

### B4. 用 PowerShell 调 GitHub API，中文变成 `????`

PowerShell 会把中文参数按系统代码页转换。正确做法：
用 `[System.IO.File]::WriteAllText($p, $json, (New-Object System.Text.UTF8Encoding($false)))`
写文件，再 `curl.exe --data-binary "@$p" -H "Content-Type: application/json; charset=utf-8"`。

### B5. `git reset --hard` 被拦（`BLOCKED by CC Safety Net`）

这台机器的安全策略禁止 agent 执行 `reset --hard`。替代方案：

```bash
git checkout -B <分支名> origin/main     # 从干净主干重开，安全
git cherry-pick -n <commit>              # 把有用的一笔挪过去
```

### B6. 想给仓库改个中文名，结果名字变成 `-`

GitHub 仓库名只接受 `A-Z a-z 0-9 - _ .`。提交中文名时 API 返回 **200 看着像成功**，
但中文被静默剥掉，只剩残余符号。**别试中文仓库名**，队名放 description 里就好。

### B7. `fatal: unable to access ... Failed to connect`

这台机器访问 github.com 经常要 2~10 秒，且偶发失败。**先重试**，通常第二次就通。
`gh` 的 API 请求也会间歇报 `dial tcp ... did not properly respond`，但同一时刻 `curl` 是通的——
所以脚本里跟 GitHub 打交道时要有重试，别一次失败就当死了。

### B8. ship.sh 报"提交说明格式不对"

说明必须 `类型: 一句话`，类型只能是 `feat / fix / refactor / test / docs / chore`。
冒号后面要有空格。例：`fix: 修正速度环积分饱和判断`。

### B9. ship.sh 报"构建失败"

去修代码。**不要**加 `--no-build` 绕过——那只是把失败推迟到合并之后。
如果构建脚本本身有问题（比如项目还是空的、没有构建入口），在 PR 描述里说明，别假装过了。

---

## C. 边界情况

### C1. 我要改的文件别人刚改过怎么办？

```bash
git log --oneline -10 -- <文件>
git diff origin/main -- <文件>
```

先读，再决定。覆盖别人的改动是这套流程里最贵的错误。

### C2. 两个 PR 改了同一处，后合并的冲突了

**由人来解冲突**（通常在 GitHub 网页点 "Resolve conflicts"，或者本地拉下来手动合）。
不要自己强行 force push 覆盖。

### C3. 发现仓库里有密钥/大文件，已经提交了

立刻告诉人，不要自己 rewrite 历史。已推到远端的密钥要**直接作废重发**，
因为它在推上去的那一刻就可能被抓走了。
