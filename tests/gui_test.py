"""End-to-end test in a throwaway profile on a nested X server (see tests/run.sh).

Drives the real Kinoklip Flatpak with keys, then checks files and pixels.
"""
import hashlib
import json
import os
import shutil
import subprocess
import sys
import time

import numpy as np
from PIL import Image

sys.path.insert(0, os.path.dirname(__file__))
from ui import Ui

HERE = os.path.dirname(os.path.abspath(__file__))
T = os.environ["T"]
OUT = T + "/stills"
DATA = T + "/data/kinoklip-still-export"
PROJECT = T + "/media/comp.kkproj"
KEY = "Ctrl+Alt+Shift+e"
TITLE = "Export Current Frame"
results = []


def check(name, ok, detail=""):
    results.append(bool(ok))
    print("%s  %s %s" % ("ok  " if ok else "FAIL", name, detail), flush=True)


def settings(**values):
    os.makedirs(DATA, exist_ok=True)
    with open(DATA + "/settings.ini", "w") as f:
        f.write("[General]\n" + "".join("%s=%s\n" % kv for kv in values.items()))


def status():
    try:
        return json.load(open(DATA + "/status.json"))
    except (OSError, ValueError):
        return {}


class App:
    def __init__(self, plugins="kkstillexport", project=PROJECT, env="", shell=""):
        if os.path.exists(DATA + "/status.json"):
            os.remove(DATA + "/status.json")
        script = ('. "%s/env.sh"; %s KKFLAGS="%s"; with_module; '
                  'KKFLAGS="${KKFLAGS/kkstillexport/%s}"; kk --no-welcome "%s"'
                  % (HERE, shell, env, plugins, project))
        self.log = open(T + "/app.log", "w")
        self.p = subprocess.Popen(["bash", "-c", script], stdout=self.log, stderr=self.log,
                                  env=dict(os.environ, DISPLAY=":9"))
        self.ui = Ui()
        self.main = self.ui.wait_window("Kinoklip 0.", 40)
        time.sleep(6)
        for _ in range(20):  # the nested server drops early input: wait until the window has focus
            focus = self.ui.d.get_input_focus().focus
            if not isinstance(focus, int) and focus.id != self.ui.root.id:
                break
            self.ui.click(840, 60)
            time.sleep(0.5)

    def close(self):
        subprocess.run(["flatpak", "kill", "org.kinoklip.Kinoklip"], stderr=subprocess.DEVNULL)
        self.p.wait(10)
        time.sleep(1)

    def go(self, frame):
        self.ui.click(900, 570)  # the timeline ruler: keys go to the timeline
        self.ui.key("Home", 0.4)
        for _ in range(frame):
            self.ui.key("Right", 0.06)
        time.sleep(0.6)

    def open(self):
        self.ui.key(KEY, 0.1)
        w = self.ui.wait_window(TITLE, 20)
        time.sleep(0.5)
        return w

    def gone(self, text=TITLE):
        end = time.time() + 8
        while time.time() < end:
            if not any(text in w[0] for w in self.ui.windows()):
                return True
            time.sleep(0.1)
        return False


def rgba(path):
    return np.array(Image.open(path).convert("RGBA")).astype(int)


def rgb(path):
    """The picture over black, as the viewer shows transparent places."""
    a = rgba(path)
    return (a[..., :3] * a[..., 3:] + 127) // 255


def only_file():
    files = os.listdir(OUT)
    return OUT + "/" + files[0] if len(files) == 1 else None


def fresh():
    shutil.rmtree(OUT, ignore_errors=True)
    os.makedirs(OUT)


def sha(path):
    return hashlib.sha256(open(path, "rb").read()).hexdigest()


def export_tests():
    settings(shortcut="Ctrl+Alt+Shift+E", folder=OUT)
    fresh()
    before = sha(PROJECT)
    app = App()
    ui = app.ui
    check("menu entry attached", status().get("state") == "attached", str(status().get("kinoklip")))
    conf = open(T + "/config/kinoklip/Kinoklip.conf").read()
    check("nothing of ours in Kinoklip.conf but the plugin switch",
          "local.still_export" not in conf and "kkstillexport" not in conf
          and "enabled\\local.still-export=true" in conf)

    app.go(10)
    app.go(10)  # again: the first keys after the start can be lost in the nested server
    check("shortcut opens the window", app.open())
    ui.key("Return", 0.5)
    check("Enter exports", app.gone())
    f = only_file()
    check("name has timeline and record timecode", f and f.endswith("/Timeline 1_01-00-00-10.png"), str(f))
    still, deliver = rgb(f), rgb(T + "/out/gl_00010.png")
    check("timeline resolution", still.shape == (1440, 2560, 3), str(still.shape))
    d = np.abs(still - deliver)
    check("same picture as Deliver (GPU, frame 10)", d.max() <= 2, "max %d mean %.5f" % (d.max(), d.mean()))
    other = np.abs(still - rgb(T + "/out/gl_00011.png"))
    check("and not the frame after it", other.max() > 50)

    size, stamp = os.path.getsize(f), os.stat(f).st_mtime_ns
    app.open()
    ui.key("Return", 1)
    ui.shot(T + "/overwrite.png")
    ui.key("Escape", 0.6)
    check("asks before replacing, Escape keeps the file", os.stat(f).st_mtime_ns == stamp and os.path.getsize(f) == size)
    ui.key("Escape", 0.5)
    app.gone()

    fresh()
    app.open()  # TIFF: name, Tab, format
    ui.type("frame.v2")
    ui.key("Tab"); ui.key("t"); ui.key("Return", 1)
    app.gone()
    f = only_file()
    ok = f and f.endswith("/frame.v2.tif") and np.abs(rgb(f) - still).max() == 0
    check("TIFF is identical to the PNG, dots in the name kept", ok, str(f))

    fresh()
    app.open()  # the format is remembered: j = JPEG
    ui.type("photo.jpg")
    ui.key("Tab"); ui.key("j"); ui.key("Return", 1)
    app.gone()
    f = only_file()
    ok = f and f.endswith("/photo.jpg") and Image.open(f).format == "JPEG" and np.abs(rgb(f) - still).mean() < 3
    check("JPEG written, suffix not doubled", ok, str(f))

    fresh()
    app.open()  # PNG with transparency
    ui.key("Tab"); ui.key("p")
    ui.key("Tab"); ui.key("Tab"); ui.key("Tab"); ui.key("space")
    ui.shot(T + "/alpha.png")
    ui.key("Return", 1)
    app.gone()
    f = only_file()
    a = rgba(f) if f else np.zeros((1, 1, 4))
    check("transparency kept on request", (a[..., 3] == 0).mean() > 0.2, "%.2f transparent" % (a[..., 3] == 0).mean())

    app.open()  # conflict: Ctrl+S is Save Project
    for _ in range(5):
        ui.key("Tab")
    ui.key("Ctrl+s", 1.5)
    ui.shot(T + "/conflict.png")
    x, y, w, h = ui.wait_window(TITLE, 1)[1:]
    ui.click(x + w - 60, y + h - 25)  # Cancel
    app.gone()
    kept = [l for l in open(DATA + "/settings.ini") if l.startswith("shortcut")]
    check("a key of another command is refused", kept == ["shortcut=Ctrl+Alt+Shift+E\n"], str(kept))

    ui.key("End", 0.8)
    ui.key("Right", 0.3)
    ui.key(KEY, 3)
    names = [w[0] for w in ui.windows()]
    ui.shot(T + "/end.png")
    print("     at the end:", [n for n in names if "Frame" in n])
    ui.key("Escape", 0.5)

    fresh()
    settings_format = [l for l in open(DATA + "/settings.ini") if l.startswith("format")]
    check("format remembered", settings_format == ["format=png\n"], str(settings_format))
    app.go(0)
    ui.key("space", 1.5)  # playback
    ui.key(KEY, 0.1)
    w = ui.wait_window(TITLE, 20)
    time.sleep(0.5)
    ui.shot(T + "/playing.png")
    ui.key("Return", 1)
    app.gone()
    f = only_file()
    n = int(f[:-4].rsplit("-", 1)[1]) + 25 * int(f[:-4].rsplit("-", 2)[1]) if f else -1
    d = np.abs(rgb(f) - rgb(T + "/out/gl_%05d.png" % n)) if n > 0 else np.array([255])
    check("during playback: holds the frame", n > 0 and d.max() <= 2, "frame %d max %d" % (n, d.max()))

    title = ui.wait_window("Kinoklip 0.", 2)[0]
    check("project not modified", sha(PROJECT) == before and "*" not in title, title)
    check("only one window left", not [x for x in ui.windows() if "Script" in x[0]])
    app.close()


def menu_layout_test():
    """Preferences > UI Settings > Menu layout, changed while the window is open."""
    settings(shortcut="Ctrl+Alt+Shift+E", folder=OUT)
    fresh()
    app = App()
    ui = app.ui
    for layout, move, menu in (("streamlined", "Down", (116, 261)), ("resolve", "Up", (120, 508))):
        ui.key("Ctrl+comma", 2.5)
        ui.click(734, 467)
        ui.key(move)
        ui.key("Return", 0.6)
        ui.click(1304, 907, wait=2)  # Save
        ui.click(90, 51, wait=1)
        ui.click(*menu, wait=1)
        ui.shot(T + "/layout-%s.png" % layout)
        for _ in range(3):
            ui.key("Escape")
        conf = open(T + "/config/kinoklip/Kinoklip.conf").read()
        app.go(3)
        opened = app.open()
        ui.key("Escape", 0.5)
        app.gone()
        check("menu layout %s, switched live" % layout, opened and "menuLayout=" + layout in conf)
    app.close()


def degraded_tests():
    settings(shortcut="Ctrl+Alt+Shift+E", folder=OUT)
    module = T + "/module/generic/libkkstillexport.so"
    shutil.copy(HERE + "/../build/libkshim.so", T + "/module/generic/")
    app = App(plugins="kshim,kkstillexport", env="--env=KSHIM=native")
    app.ui.shot(T + "/native.png")
    check("native command: ours steps aside", status().get("state") == "native", str(status().get("detail")))
    check("and says so once", app.ui.wait_window("Current Frame as Still", 1))
    app.close()
    app = App(plugins="kshim,kkstillexport", env="--env=KSHIM=native")
    check("not again on the next start", not app.ui.wait_window("Current Frame as Still", 1))
    app.close()

    app = App(plugins="kshim,kkstillexport", env="--env=KSHIM=menus")
    time.sleep(18)
    app.ui.shot(T + "/menus.png")
    check("unknown menus: nothing added, person told", status().get("state") == "no_menu"
          and app.ui.wait_window("Current Frame as Still", 1))
    app.close()
    os.remove(T + "/module/generic/libkshim.so")

    with open(DATA + "/attaching", "w") as f:
        f.write(status().get("kinoklip", ""))
    app = App()
    check("crash guard switches the module off", status().get("state") == "disabled" and app.main)
    app.close()
    os.remove(DATA + "/attaching")

    saved = open(module, "rb").read()
    open(module, "wb").write(saved[:4000])
    app = App()
    check("damaged module: Kinoklip starts as usual", app.main and not status())
    app.close()
    os.remove(module)
    app = App()
    check("missing module: Kinoklip starts as usual", app.main and not status())
    app.close()
    open(module, "wb").write(saved)

    app = App(shell="kk plugin disable --id local.still-export;")
    app.ui.key(KEY, 1.5)
    app.ui.shot(T + "/off.png")
    check("plugin switched off: explains how to switch it on",
          app.ui.wait_window("Current Frame as Still", 1) and status().get("scriptEnabled") is False)
    app.close()


if __name__ == "__main__":
    which = sys.argv[1:] or ["export", "menus", "degraded"]
    if "export" in which:
        export_tests()
    if "menus" in which:
        menu_layout_test()
    if "degraded" in which:
        degraded_tests()
    print("%d of %d passed" % (sum(results), len(results)))
    sys.exit(0 if all(results) else 1)
