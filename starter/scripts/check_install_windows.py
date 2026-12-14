#!/usr/bin/env python3
"""Exercise silent Windows install, upgrade, repair and uninstall with disposable agent configurations."""
import argparse
import hashlib
import json
import os
import re
from pathlib import Path
import subprocess
import tempfile
import time
import winreg

parser = argparse.ArgumentParser(description=__doc__)
parser.add_argument("setup", type=Path)
parser.add_argument("--previous-setup", type=Path, required=True, help="An older-version setup containing the updater")
args = parser.parse_args()

MARKER = "--registration agent-pet-v1"
UNRELATED = {"type": "command", "command": "cmd /c exit 0", "timeout": 5}
UNINSTALL_KEY = r"Software\Microsoft\Windows\CurrentVersion\Uninstall\{8441EED6-7EE4-4267-AADE-8840188C4202}_is1"
RUN_KEY = r"Software\Microsoft\Windows\CurrentVersion\Run"


def handlers(config):
    return [handler for groups in config.get("hooks", {}).values() for group in groups for handler in group["hooks"]]


def owned(config):
    return [handler for handler in handlers(config)
            if handler.get("args", [])[-2:] == ["--registration", "agent-pet-v1"] or handler.get("command", "").endswith(MARKER)]


def login_value():
    try:
        with winreg.OpenKey(winreg.HKEY_CURRENT_USER, RUN_KEY) as key:
            return winreg.QueryValueEx(key, "Agent Pet")[0]
    except FileNotFoundError:
        return None


def uninstall_value(name):
    try:
        with winreg.OpenKey(winreg.HKEY_CURRENT_USER, UNINSTALL_KEY) as key:
            return winreg.QueryValueEx(key, name)[0]
    except FileNotFoundError:
        return None


if login_value() is not None or uninstall_value("Inno Setup: App Path") is not None:
    raise SystemExit("Agent Pet is already registered; run this check under a disposable Windows user")

data = Path(os.environ["APPDATA"]) / "agent-pet"
updates = data / "updates"
result_file = updates / "result.txt"
preferences = data / "preferences.json"
if any(path.exists() for path in (preferences, result_file, updates / "pending.json", updates / "state.json")):
    raise SystemExit("Existing Agent Pet data found; run this check under a disposable Windows user")

with tempfile.TemporaryDirectory(prefix="agent pet check ") as temporary:
    root = Path(temporary)
    env = dict(os.environ, CLAUDE_CONFIG_DIR=str(root / "claude"), CODEX_HOME=str(root / "codex"),
               OPENCODE_CONFIG_DIR=str(root / "opencode"), ANTIGRAVITY_CONFIG_DIR=str(root / "antigravity"),
               XDG_RUNTIME_DIR=str(root / "runtime"))  # Hooks send to a separate pipe, away from a running pet.
    prefix = root / "My Apps" / "AgentPet"
    cli = prefix / "agent-pet-cli.exe"

    def run(*command, check=True, **kwargs):
        result = subprocess.run(command, env=env, text=True, capture_output=True, timeout=300, **kwargs)
        if check and result.returncode:
            raise SystemExit(f"{command} failed ({result.returncode}):\n{result.stdout}{result.stderr}")
        return result

    def install(setup, folder, log, tasks=None, *, check=True):
        command = [str(setup), "/VERYSILENT", "/SUPPRESSMSGBOXES", "/NORESTART", f"/DIR={folder}",
                   f"/LOG={root / log}"]
        if tasks is not None:
            command.append(f"/TASKS={tasks}")
        return run(*command, check=check)

    def setup_log(name):
        return (root / name).read_text(encoding="utf-8-sig", errors="replace")

    def uninstall(folder):
        uninstaller = folder / "unins000.exe"
        run(str(uninstaller), "/VERYSILENT", "/SUPPRESSMSGBOXES", "/NORESTART")
        # The uninstaller continues from a temporary copy.
        deadline = time.monotonic() + 120
        while (folder / "agent-pet.exe").exists() or uninstaller.exists() or uninstall_value("UninstallString"):
            if time.monotonic() > deadline:
                raise SystemExit(f"Uninstall did not remove the application and registration for {folder}")
            time.sleep(1)

    claude = root / "claude/settings.json"
    claude.parent.mkdir()
    seeded = {"model": "keep-me", "hooks": {"Stop": [{"hooks": [UNRELATED]}]}}
    claude.write_text(json.dumps(seeded, indent=4) + "\n")
    codex = root / "codex/hooks.json"

    # Refuse to write into a folder that holds another program's files.
    foreign = root / "Other App"
    foreign.mkdir()
    (foreign / "notes.txt").write_text("not ours")
    refused = install(args.setup, foreign, "foreign.log", check=False)
    if refused.returncode == 0 or (foreign / "agent-pet.exe").exists() or (foreign / "notes.txt").read_text() != "not ours":
        raise SystemExit(f"Setup wrote into a foreign folder (exit {refused.returncode})")

    fresh = root / "Fresh"
    fresh_cli = fresh / "agent-pet-cli.exe"
    initial_claude = claude.read_bytes()
    install(args.setup, fresh, "fresh.log")
    run(str(fresh_cli), "--version")
    if (claude.read_bytes() != initial_claude or codex.exists() or login_value() is not None or preferences.exists()
            or "Agent Pet setup task" in setup_log("fresh.log")):
        raise SystemExit("Fresh setup applied optional tasks without being asked")
    uninstall(fresh)

    bad_config = b"{malformed"
    claude.write_bytes(bad_config)
    install(args.setup, fresh, "optional.log", "claude,login")
    run(str(fresh_cli), "--version")
    optional_log = setup_log("optional.log")
    if "Could not configure Claude Code hooks. Malformed JSON configuration" not in optional_log:
        raise SystemExit(f"Setup did not log the Claude Code configuration error:\n{optional_log}")
    if "Start at sign-in enabled." not in optional_log or login_value() != f'"{fresh / "agent-pet.exe"}"':
        raise SystemExit("Setup did not complete or log the other selected task")
    if claude.read_bytes() != bad_config:
        raise SystemExit("Setup changed the malformed Claude Code configuration")
    claude.write_bytes(initial_claude)
    uninstall(fresh)

    # The fixture's pet must not look for updates itself: it would replace 0.0.1 with the latest public release in the
    # middle of this check. The updater helper is driven directly below.
    updates.mkdir(parents=True, exist_ok=True)
    (updates / "state.json").write_text(json.dumps({"format": 1, "mode": 0, "enabled": False}))
    install(args.previous_setup, prefix, "install.log", "desktopicon,claude,codex,login,autostart")
    for name in ("agent-pet.exe", "agent-pet-cli.exe", "agent-pet-updater.exe", "artwork.rcc", "INSTALL.txt", "LICENSE", "unins000.exe"):
        if not (prefix / name).is_file():
            raise SystemExit(f"Missing installed file {name}")
    print(run(str(cli), "--version").stdout.strip())

    # Claude Code runs the exec form directly; Codex runs its command through cmd.exe.
    config = json.loads(claude.read_text())
    if config["model"] != "keep-me" or UNRELATED not in handlers(config):
        raise SystemExit(f"Unrelated Claude Code settings changed: {config}")
    claude_hooks = owned(config)
    if not claude_hooks or any(Path(handler["command"]) != cli for handler in claude_hooks):
        raise SystemExit(f"Unexpected Claude Code hooks: {claude_hooks}")
    codex_hooks = owned(json.loads(codex.read_text()))
    if not codex_hooks or any(" " in handler["command"].split(" hook ")[0] for handler in codex_hooks):
        raise SystemExit(f"Unexpected Codex hooks: {codex_hooks}")
    payload = json.dumps({"session_id": "check", "hook_event_name": "SessionStart"})
    first = claude_hooks[0]
    for command in ([first["command"], *first["args"]], ["cmd.exe", "/e:ON", "/v:OFF", "/d", "/c", codex_hooks[0]["command"]]):
        result = run(*command, input=payload)
        if result.stdout or result.stderr:
            raise SystemExit(f"Hook {command} wrote output: {result.stdout}{result.stderr}")
    if login_value() != f'"{prefix / "agent-pet.exe"}"':
        raise SystemExit(f"Unexpected login entry: {login_value()!r}")

    # Rerunning the old installer keeps one set of hooks and the login entry.
    install(args.previous_setup, prefix, "reinstall.log")
    if owned(json.loads(claude.read_text())) != claude_hooks or login_value() is None:
        raise SystemExit("Upgrade changed the hooks or the login entry")

    # Exercise the real automatic updater, including its external runtime copy and re-verification.
    previous_version = run(str(cli), "--version").stdout.split()[1]
    match = re.fullmatch(r"agent-pet-(\d+\.\d+\.\d+)-windows-x86_64-setup\.exe", args.setup.name)
    if not match:
        raise SystemExit(f"Unexpected target setup name: {args.setup.name}")
    version = match.group(1)
    if tuple(map(int, previous_version.split("."))) >= tuple(map(int, version.split("."))):
        raise SystemExit(f"Fixture {previous_version} must be older than target {version}")
    if uninstall_value("DisplayVersion") != previous_version:
        raise SystemExit("Fixture executable and uninstall entry disagree")
    selected_tasks = uninstall_value("Inno Setup: Selected Tasks")
    if "desktopicon" not in selected_tasks.split(","):
        raise SystemExit("Fixture did not preserve the selected desktop icon task")
    digest = "sha256:" + hashlib.sha256(args.setup.read_bytes()).hexdigest()
    helper = prefix / "agent-pet-updater.exe"
    canonical = prefix.resolve().as_posix()
    corrupted = subprocess.run([str(helper), "--apply", canonical, str(args.setup.resolve()), "sha256:" + "0" * 64,
                                version, "0", "--version"], env=env, timeout=30)
    if corrupted.returncode != 1 or not result_file.exists() or "checksum" not in result_file.read_text(encoding="utf-8"):
        raise SystemExit(f"Automatic updater did not report the checksum mismatch (exit {corrupted.returncode})")
    result_file.unlink(missing_ok=True)
    run(str(helper), "--apply", canonical, str(args.setup.resolve()), digest, version, "0", "--version")
    deadline = time.monotonic() + 300
    while not result_file.exists():
        if time.monotonic() > deadline:
            raise SystemExit("Automatic updater did not finish")
        time.sleep(1)
    result = result_file.read_text(encoding="utf-8")
    if result != f"Updated to {version}.":
        raise SystemExit(f"Automatic update failed: {result}\n" +
                         (updates / "setup.log").read_text(encoding="utf-8-sig", errors="replace"))
    if owned(json.loads(claude.read_text())) != claude_hooks or owned(json.loads(codex.read_text())) != codex_hooks:
        raise SystemExit("Automatic update changed registered hooks")
    if login_value() != f'"{prefix / "agent-pet.exe"}"':
        raise SystemExit("Automatic update changed the login entry")
    installed_version = run(str(cli), "--version").stdout.split()[1]
    if installed_version != version or installed_version == previous_version:
        raise SystemExit(f"Automatic update did not replace {previous_version} with {version}: {installed_version}")
    if uninstall_value("DisplayVersion") != version:
        raise SystemExit("Automatic update did not update its uninstall version")
    if uninstall_value("Inno Setup: Selected Tasks") != selected_tasks:
        raise SystemExit("Automatic update changed the saved installer task selection")
    if not (prefix / "unins000.dat").is_file():
        raise SystemExit("Automatic update lost its uninstall log")
    result_file.unlink()
    time.sleep(2)

    # A stale registry entry plus generic Inno filenames must not take ownership of a reused folder.
    saved = root / "Saved installation"
    prefix.rename(saved)
    prefix.mkdir()
    foreign_files = (prefix / "unins000.exe", prefix / "unins000.dat")
    for file in foreign_files:
        file.write_bytes(b"other application")
    refused = install(args.setup, prefix, "stale.log", check=False)
    if (refused.returncode == 0 or (prefix / "agent-pet.exe").exists()
            or any(file.read_bytes() != b"other application" for file in foreign_files)):
        raise SystemExit(f"Setup accepted a stale registration for a reused folder (exit {refused.returncode})")
    for file in foreign_files:
        file.unlink()
    prefix.rmdir()
    saved.rename(prefix)

    # Repair must work when the pet cannot launch, and must not replay stale startup or agent choices.
    run(str(cli), "autostart", "disable", "--when-idle", "hide")
    login_before = login_value()
    prefs_before, claude_before, codex_before = (path.read_bytes() for path in (preferences, claude, codex))
    executable = prefix / "agent-pet.exe"
    artwork = prefix / "artwork.rcc"
    executable_before, artwork_before = executable.read_bytes(), artwork.read_bytes()
    executable.unlink()
    artwork.unlink()
    install(args.setup, prefix, "repair.log")
    if executable.read_bytes() != executable_before or artwork.read_bytes() != artwork_before:
        raise SystemExit("Repair did not restore the missing files")
    if ((preferences.read_bytes(), claude.read_bytes(), codex.read_bytes(), login_value())
            != (prefs_before, claude_before, codex_before, login_before)
            or uninstall_value("Inno Setup: Selected Tasks") != selected_tasks
            or "Agent Pet setup task" in setup_log("repair.log")):
        raise SystemExit("Repair changed settings, hooks, startup registration or saved task choices")

    uninstall(prefix)
    if json.loads(claude.read_text()) != seeded:
        raise SystemExit(f"Uninstall did not restore Claude Code settings: {claude.read_text()}")
    if owned(json.loads(codex.read_text())):
        raise SystemExit(f"Uninstall left Codex hooks: {codex.read_text()}")
    if login_value() is not None:
        raise SystemExit("Uninstall left the login entry")
    if preferences.read_bytes() != prefs_before:
        raise SystemExit("Uninstall changed user preferences")
    preferences.unlink()
    (updates / "state.json").unlink()
    print(f"{args.setup.name}: install, hooks, automatic update, repair and uninstall passed")
