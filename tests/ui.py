"""Small X11 driver for the tests: keys, clicks, window list and screenshots on the test display."""
import subprocess
import sys
import time

from Xlib import X, XK, display
from Xlib.ext import xtest

NAMES = {"Return": XK.XK_Return, "Escape": XK.XK_Escape, "Tab": XK.XK_Tab, "Left": XK.XK_Left,
         "Right": XK.XK_Right, "Down": XK.XK_Down, "Up": XK.XK_Up, "space": XK.XK_space,
         "Home": XK.XK_Home, "End": XK.XK_End, "BackSpace": XK.XK_BackSpace, "F10": XK.XK_F10}
MODS = {"Ctrl": XK.XK_Control_L, "Shift": XK.XK_Shift_L, "Alt": XK.XK_Alt_L}


class Ui:
    def __init__(self, name=":9"):
        self.name = name
        self.d = display.Display(name)
        self.root = self.d.screen().root

    def _code(self, sym):
        return self.d.keysym_to_keycode(sym)

    def key(self, combo, wait=0.25):
        *mods, key = combo.split("+")
        codes = [self._code(MODS[m]) for m in mods]
        sym = NAMES.get(key) or XK.string_to_keysym(key)
        for c in codes:
            xtest.fake_input(self.d, X.KeyPress, c)
        xtest.fake_input(self.d, X.KeyPress, self._code(sym))
        xtest.fake_input(self.d, X.KeyRelease, self._code(sym))
        for c in reversed(codes):
            xtest.fake_input(self.d, X.KeyRelease, c)
        self.d.sync()
        time.sleep(wait)

    def type(self, text):
        special = {"/": "slash", "-": "minus", ".": "period", " ": "space", "_": "underscore"}
        for ch in text:
            name = special.get(ch, ch)
            shift = ch.isupper() or ch == "_"
            self.key(("Shift+" if shift else "") + name, 0.03)

    def click(self, x, y, button=1, wait=0.4):
        xtest.fake_input(self.d, X.MotionNotify, x=x, y=y)
        self.d.sync()
        time.sleep(0.1)
        xtest.fake_input(self.d, X.ButtonPress, button)
        xtest.fake_input(self.d, X.ButtonRelease, button)
        self.d.sync()
        time.sleep(wait)

    def move(self, x, y, wait=0.4):
        xtest.fake_input(self.d, X.MotionNotify, x=x, y=y)
        self.d.sync()
        time.sleep(wait)

    def windows(self):
        out = []

        def walk(w, depth):
            for c in w.query_tree().children:
                try:
                    a = c.get_attributes()
                    if a.map_state == X.IsViewable:
                        n = c.get_full_text_property(self.d.intern_atom("_NET_WM_NAME")) or c.get_wm_name()
                        if n:
                            g = c.get_geometry()
                            p = c.translate_coords(self.root, 0, 0)
                            out.append((str(n), -p.x, -p.y, g.width, g.height))
                        if depth < 3:
                            walk(c, depth + 1)
                except Exception:
                    pass
        walk(self.root, 0)
        return out

    def wait_window(self, text, seconds=20):
        end = time.time() + seconds
        while time.time() < end:
            for w in self.windows():
                if text in w[0]:
                    return w
            time.sleep(0.1)
        return None

    def shot(self, path):
        subprocess.run(["import", "-display", self.name, "-window", "root", path], check=True)


if __name__ == "__main__":
    ui = Ui()
    print(ui.windows())
    if len(sys.argv) > 1:
        ui.shot(sys.argv[1])
