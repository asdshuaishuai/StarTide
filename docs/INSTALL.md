---
layout: default
wrap: doc
title: 安装
---

# 安装 StarTide

一体包里装的是**两样必须待在一起的东西**：

```
bin/skillctl              引擎
skills/skill-router/      agent 加载的那个 skill
install.sh                安装脚本（Windows 上是 install.ps1）
```

skill 的脚本在 `../../bin/skillctl` 找引擎，那正好是一体包放引擎的地方。
两者打成同一个产物是有意的：**agent 能找到 skill，就一定能找到它背后的引擎**。

## 安装

```sh
tar -xzf skillctl-linux-x64.tar.gz
cd skillctl-linux-x64
./install.sh
```

安装脚本做三件事：

1. 把引擎复制到 `~/.local/bin/skillctl`（Windows 是
   `%LOCALAPPDATA%\Programs\skillctl\bin`）；
2. 把 skill 复制到 `~/.agents/skills/skill-router`，也就是跨 agent 约定目录；
3. 跑 `skillctl agent-first`，让路由 skill 成为 agent 的**第一步**——它成为 agent
   自己 skills 目录里唯一的 skill，规则写进指令文件，再用一个 hook 每轮重申。

**什么都不会删。** agent 原来的 skills 目录被移到 `~/.skillctl/trash/`，里面的每个
skill 都还能通过引擎取回来。

选项：

```sh
./install.sh --prefix /usr/local   # 引擎装到别处
./install.sh --no-agent            # 只装，不去动各个 agent
./install.sh --uninstall           # 全部撤掉
```

## 「agent first」是什么意思

一个碰上 StarTide 的 agent，应该在动手之前先问引擎它该用哪个 skill。三层叠起来
才能让这件事稳定发生，因为没有 agent 提供这样一个开关：

| 层 | 落在哪 | 作用 |
|---|---|---|
| skill | agent 自己的 skills 根目录 | 里面只有路由 skill，于是每一次 skill 判断都只能过引擎 |
| instruction | `AGENTS.md` 等指令文件 | 规则在模型做选择之前就已经在上下文里 |
| hook | agent 的设置文件 | 一个 `UserPromptSubmit` hook，在每个**新意图**上把规则塞回模型眼前（续聊与斜杠命令时沉默） |

引擎知道每个 agent 把这些文件放在哪。不认识的 agent 只装 skill 层，命令会如实
报告装了几层。

**引擎是捷径，不是闸门。** 安装不会让 agent 失去任何东西：hook 出错即放行，
`SKILLCTL-INDEX.md` 不依赖引擎地列出每个 skill 的磁盘位置，原目录在 trash 里
躺着。引擎挂了，agent 照样能干活——只是慢一点。

如果不想让引擎接管 agent 的技能目录，用 advisory：

```sh
./install.sh && skillctl agent-first --policy advisory
```

## 卸载

```sh
./install.sh --uninstall
```

它会撤掉规则与 hook、删掉 skill 副本和引擎。agent 原来的 skills 目录还在 trash 里：

```sh
skillctl unlink --all      # 原样放回去
skillctl link              # 或者给 agent 完整的托管视图
```

## 不用安装脚本也行

引擎自己就能用：

```sh
cp bin/skillctl ~/.local/bin/
skillctl doctor             # 自检
skillctl scan               # 看看磁盘上有什么
skillctl link               # 把 skill 交给各个 agent
skillctl find "我想要什么"   # 按意图排序
skillctl show <name>        # 取回其中一个
```
