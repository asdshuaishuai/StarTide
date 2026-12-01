# Installing StarTide

A StarTide bundle holds two things that belong together:

```
bin/skillctl              the engine
skills/skill-router/      the skill an agent loads to reach the engine
install.sh                the installer (install.ps1 on Windows)
```

The skill's helper script looks for the engine at `../../bin/skillctl`, which
is exactly where the bundle keeps it. The two are shipped as one artifact on
purpose: an agent that finds the skill can always find the engine behind it.

## Install

```sh
tar -xzf skillctl-linux-x64.tar.gz
cd skillctl-linux-x64
./install.sh
```

The installer does three things:

1. copies the engine to `~/.local/bin/skillctl` (`%LOCALAPPDATA%\Programs\skillctl\bin` on
   Windows);
2. copies the skill to `~/.agents/skills/skill-router`, the directory every
   agent that follows the cross-agent convention can see;
3. runs `skillctl agent-first`, which makes the router the agent's **first
   move**: the only skill in the agent's own skills root, the routing rule in
   its instruction file, and a hook that puts the rule in front of the model
   on every prompt.

Nothing is deleted. The agent's original skills directory is moved into
`~/.skillctl/trash/`, and every skill it held is reachable again through the
engine.

Options:

```sh
./install.sh --prefix /usr/local   # put the engine somewhere else
./install.sh --no-agent            # install only, leave the agents alone
./install.sh --uninstall           # take it back out
```

## What "agent first" means

An agent that meets StarTide should ask the engine which skill it needs
before it does anything else. Three layers make that stick, because no agent
offers a single switch for it:

| Layer | Where | What it does |
|---|---|---|
| the skill | the agent's own skills root | the router is the only skill there, so every skill decision has to go through the engine |
| the instruction | `AGENTS.md` and friends | the routing rule is in the model's context before it picks anything |
| the hook | the agent's settings file | a `UserPromptSubmit` hook puts the rule in front of the model on **every** prompt |

The engine knows where each agent keeps those files. Agents it does not know
get the skill layer only; the command says which layers it applied.

## Uninstall

```sh
./install.sh --uninstall
```

This takes the routing rule and the hook back out, removes the skill copy and
the engine. The agents' original skills directories are still in the trash:

```sh
skillctl unlink --all      # put them back
skillctl link              # or give the agents the full managed view
```

## Without the installer

The engine works on its own too:

```sh
cp bin/skillctl ~/.local/bin/
skillctl doctor            # check the machine
skillctl scan              # see what is there
skillctl link              # hand the skills to the agents
skillctl find "what I need" # rank the skills against an intent
skillctl show <name>       # read one of them
```
