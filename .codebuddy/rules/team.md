---
description: 本队的代码上传与协作规则（比赛仓库）
alwaysApply: true
---

# 本仓库的规矩

完整规则在仓库根目录的 **`AGENTS.md`**，动手前先读它。
下面是每次都必须遵守的几条，重复一遍以免漏掉。

## 上传只有一条路

改完代码，执行：

```bash
bash scripts/ship.sh "fix: 一句话说明"
```

它会自动开分支、编译、提交、推送、开 PR。

**不要自己执行 `git push` 到 main，不要 `git commit` 到 main，不要 `git push --force`。**

## 一个 PR 只做一件事

修 bug 就只修 bug。**不要顺手重构、不要顺手格式化没改过的文件**——
这会让另一个 AI 的审查完全失效。

## 不要改共享契约而不说明

引脚定义、寄存器映射、通信协议、参数表、全局配置 —— 要改就在 PR 描述里单独列一段「契约变更」。

## 不要提交

- 构建产物：`build/`、`.pio/`、`*.o`、`*.elf`、`*.bin`、`*.hex`
- 密钥：token、密码、WiFi 口令、私钥（走 `.env`）

## commit message 格式

`类型: 一句话`，类型只用 `feat / fix / refactor / test / docs / chore`。

## 动手前

```bash
git log --oneline -10 -- <你要改的文件>
```

最近有人改过这个文件，先读他的改动，不要覆盖。

## 不确定的时候

写 `TODO: 说明` 并在 PR 里讲清楚，**不要猜一个能编译但可能错的实现**。

---

完整的"改了什么/为什么/怎么验证的"要按 `.github/pull_request_template.md` 填。
