#!/usr/bin/env python3
# Span groups: the daemon reports them, resolves them against Hyprland's
# monitors, sends the renderer one slice per member, and keeps a still on the
# renderer while a group is drawn as one picture.
import importlib.util
import json
import os
import shutil
import socket
import subprocess
import sys
import tempfile
import threading
import time
from pathlib import Path

HERE = Path(__file__).resolve().parent
spec = importlib.util.spec_from_file_location("owe_daemon_test", HERE / "daemon.py")
harness = importlib.util.module_from_spec(spec)
spec.loader.exec_module(harness)
call = harness.call
check = harness.check

DESK = [
    {"name": "DP-6", "description": "Wide Main", "x": 0, "y": 0, "width": 3840, "height": 2160,
     "scale": 1.5, "transform": 0, "disabled": False},
    {"name": "DP-5", "description": "Side A", "x": 2560, "y": 0, "width": 1920, "height": 1080,
     "scale": 1, "transform": 1, "disabled": False},
    {"name": "DP-4", "description": "Side B", "x": 3640, "y": 0, "width": 1920, "height": 1080,
     "scale": 1, "transform": 3, "disabled": False},
]


class FakeHyprland:
    """Answers j/monitors and j/clients, and keeps event connections open."""

    def __init__(self, directory):
        self.directory = directory
        self.monitors = DESK
        self.events = []
        self.lock = threading.Lock()
        directory.mkdir(parents=True)
        self.request = self._listen(".socket.sock", self._serve_request)
        self.event = self._listen(".socket2.sock", self._serve_event)

    def _listen(self, name, handler):
        server = socket.socket(socket.AF_UNIX)
        server.bind(str(self.directory / name))
        server.listen()
        threading.Thread(target=self._accept, args=(server, handler), daemon=True).start()
        return server

    def _accept(self, server, handler):
        while True:
            try:
                client, _ = server.accept()
            except OSError:
                return
            threading.Thread(target=handler, args=(client,), daemon=True).start()

    def _serve_request(self, client):
        with client:
            request = client.recv(4096).decode()
            with self.lock:
                if request == "j/monitors":
                    reply = json.dumps(self.monitors)
                elif request == "j/clients":
                    reply = "[]"
                else:
                    reply = '{"int": 1}'
            client.sendall(reply.encode())

    def _serve_event(self, client):
        with self.lock:
            self.events.append(client)

    def set_monitors(self, monitors, event):
        with self.lock:
            self.monitors = monitors
            for client in self.events:
                try:
                    client.sendall(event.encode() + b"\n")
                except OSError:
                    pass


def commands(root, name):
    path = root / "commands.jsonl"
    lines = path.read_text().splitlines() if path.exists() else []
    return [json.loads(line) for line in lines if json.loads(line).get("cmd") == name]


def wait_for(condition, seconds=8):
    deadline = time.monotonic() + seconds
    while time.monotonic() < deadline:
        value = condition()
        if value:
            return value
        time.sleep(0.05)
    return condition()


def start(root, owed, config_text, background):
    shutil.copy2(owed, root / "owed")
    mock = root / "owe-render"
    mock.write_text(harness.MOCK)
    mock.chmod(0o755)
    current = root / "omarchy/current"
    current.mkdir(parents=True)
    (current / "background").symlink_to(root / background)
    (root / "owe").mkdir()
    (root / "owe/config.toml").write_text(config_text)
    bin_dir = root / "bin"
    bin_dir.mkdir()
    shell_stub = bin_dir / "omarchy-shell"
    shell_stub.write_text("#!/bin/sh\nprintf '%s\\n' \"$*\" >>\"$OWE_TEST_SHELL_LOG\"\nexit 0\n")
    shell_stub.chmod(0o755)
    env = os.environ.copy()
    env.update(XDG_RUNTIME_DIR=str(root), XDG_CONFIG_HOME=str(root),
               XDG_STATE_HOME=str(root), XDG_CACHE_HOME=str(root),
               HYPRLAND_INSTANCE_SIGNATURE="test",
               DBUS_SYSTEM_BUS_ADDRESS=f"unix:path={root}/no-system-bus", OWE_DRM_DPMS="0",
               OWE_TEST_SHELL_LOG=str(root / "shell.log"))
    env["PATH"] = f"{bin_dir}:{env.get('PATH', '')}"
    log = (root / "daemon.log").open("w")
    daemon = subprocess.Popen([str(root / "owed"), "--socket", str(root / "control.sock")],
                              env=env, stdout=log, stderr=log)
    check(wait_for(lambda: (root / "control.sock").exists()), "daemon socket appeared")
    return daemon


def test_config_reports_groups(owed):
    with tempfile.TemporaryDirectory(prefix="owe-span-") as directory:
        root = Path(directory)
        hypr = FakeHyprland(root / "hypr/test")
        (root / "still.png").write_bytes(b"test")
        daemon = start(root, owed, '[span]\ngroups = [["Side A", "Side B"]]\n', "still.png")
        try:
            reply = call(root / "control.sock", "config")
            check(reply.get("span_groups") == [["Side A", "Side B"]],
                  "config reports span groups", json.dumps(reply))
        finally:
            daemon.terminate()
            daemon.wait(5)
            hypr.request.close()
            hypr.event.close()


def main():
    owed = Path(sys.argv[1]).resolve()
    test_config_reports_groups(owed)
    print("span daemon tests passed")


if __name__ == "__main__":
    main()
