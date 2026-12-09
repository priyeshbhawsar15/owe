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
        self.layers = {}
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
                elif request == "j/layers":
                    reply = json.dumps(self.layers)
                else:
                    reply = '{"int": 1}'
            client.sendall(reply.encode())

    def _serve_event(self, client):
        with self.lock:
            self.events.append(client)

    def set_layers(self, level, event):
        """Put the shell's omarchy-background layer at one level on DP-6."""
        with self.lock:
            self.layers = {"DP-6": {"levels": {level: [{"namespace": "omarchy-background"}]}}}
        self.set_monitors(self.monitors, event)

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



def with_daemon(owed, config_text, background, body):
    with tempfile.TemporaryDirectory(prefix="owe-span-") as directory:
        root = Path(directory)
        hypr = FakeHyprland(root / "hypr/test")
        (root / "good.mp4").write_bytes(b"test")
        (root / "still.png").write_bytes(b"test")
        daemon = start(root, owed, config_text, background)
        try:
            body(root, hypr)
        except SystemExit:
            print((root / "daemon.log").read_text(), file=sys.stderr)
            raise
        finally:
            daemon.terminate()
            daemon.wait(5)
            hypr.request.close()
            hypr.event.close()


GROUP = '[span]\ngroups = [["Side A", "Side B"]]\n'


def spans_with_outputs(root):
    return [c for c in commands(root, "span") if c.get("outputs")]


def test_span_sent_to_renderer(owed):
    def body(root, hypr):
        sent = wait_for(lambda: spans_with_outputs(root))
        check(sent, "renderer received a span command")
        outputs = sent[-1]["outputs"]
        check([o["name"] for o in outputs] == ["DP-5", "DP-4"], "both side monitors", json.dumps(outputs))
        check(outputs[0]["w"] == 0.5 and outputs[1]["x"] == 0.5, "each side is half", json.dumps(outputs))
    with_daemon(owed, GROUP, "good.mp4", body)


def test_span_cleared_when_member_disabled(owed):
    def body(root, hypr):
        check(wait_for(lambda: spans_with_outputs(root)), "span sent first")
        hypr.set_monitors([m for m in DESK if m["name"] != "DP-4"], "monitorremoved>>DP-4")
        cleared = wait_for(lambda: commands(root, "span")[-1]["outputs"] == [])
        check(cleared, "an empty span list follows the monitor's removal",
              json.dumps(commands(root, "span")))
    with_daemon(owed, GROUP, "good.mp4", body)


def test_span_never_sent_for_unmatched_group(owed):
    def body(root, hypr):
        check(wait_for(lambda: commands(root, "load")), "video loaded")
        time.sleep(1)
        check(not spans_with_outputs(root), "no slices for names that match nothing",
              json.dumps(commands(root, "span")))
    with_daemon(owed, '[span]\ngroups = [["X", "Y"]]\n', "good.mp4", body)


def test_still_stays_on_renderer_with_span(owed):
    def body(root, hypr):
        loaded = wait_for(lambda: [c for c in commands(root, "load") if c.get("kind") == "still"])
        check(loaded, "the renderer loads the still itself")
        status = wait_for(lambda: call(root / "control.sock", "status").get("engine") == "renderer"
                          and call(root / "control.sock", "status"))
        check(status, "engine is the renderer for a spanned still",
              json.dumps(call(root / "control.sock", "status")))
    with_daemon(owed, GROUP, "still.png", body)


def test_still_goes_to_shell_without_span(owed):
    def body(root, hypr):
        time.sleep(1.5)
        status = call(root / "control.sock", "status")
        check(status.get("engine") == "shell", "a still without span stays with the shell",
              json.dumps(status))
    with_daemon(owed, '[span]\ngroups = [["X", "Y"]]\n', "still.png", body)


def suspends(root):
    path = root / "shell.log"
    lines = path.read_text().splitlines() if path.exists() else []
    return [line for line in lines if line == "background setSuspended true"]


def test_restarted_shell_suspended_again(owed):
    def body(root, hypr):
        check(wait_for(lambda: call(root / "control.sock", "status").get("engine") == "renderer"),
              "a spanned still is on the renderer")
        check(wait_for(lambda: suspends(root)), "the shell's background was suspended")
        before = len(suspends(root))
        hypr.set_monitors(DESK, "openlayer>>some-widget")
        time.sleep(0.5)
        check(len(suspends(root)) == before, "another layer leaves the shell alone",
              (root / "shell.log").read_text())
        # A suspended shell keeps a clear layer at the Bottom level under the
        # same namespace; the startup cover uses it on the Overlay level.
        hypr.set_layers("1", "openlayer>>omarchy-background")
        hypr.set_layers("3", "openlayer>>omarchy-background")
        time.sleep(0.5)
        check(len(suspends(root)) == before, "the clear layer and the cover leave the shell alone",
              (root / "shell.log").read_text())
        # A restarted shell maps its background again, unsuspended, over the
        # renderer's surfaces.
        hypr.set_layers("0", "openlayer>>omarchy-background")
        check(wait_for(lambda: len(suspends(root)) > before),
              "a shell background that comes back is suspended again",
              (root / "shell.log").read_text())
    with_daemon(owed, GROUP, "still.png", body)


def main():
    owed = Path(sys.argv[1]).resolve()
    test_config_reports_groups(owed)
    test_span_sent_to_renderer(owed)
    test_span_cleared_when_member_disabled(owed)
    test_span_never_sent_for_unmatched_group(owed)
    test_still_stays_on_renderer_with_span(owed)
    test_still_goes_to_shell_without_span(owed)
    test_restarted_shell_suspended_again(owed)
    print("span daemon tests passed")


if __name__ == "__main__":
    main()
