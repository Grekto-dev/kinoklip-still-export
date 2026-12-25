# SPDX-License-Identifier: GPL-3.0-or-later
"""Current Frame as Still: the timeline frame at the playhead as a picture.

Everything goes through Kinoklip's public command layer: `session.info` tells where the playhead
is, `frame.export` renders that frame with the compositor the viewer and the Deliver page use.

Two ways to run:

* From File > Export (the Qt module of this customisation). The module sets KSTILL_DIR; the script
  puts frame.png and result.json there and the module shows the save window.
* From Workspace > Scripts, with nothing but this plugin installed. The script asks for the file
  itself (zenity, part of the Flatpak runtime) and writes a PNG.
"""

import json
import os
import re
import shutil
import struct
import subprocess
import sys
import tempfile

import kinoklip

# The commands and parameters this script relies on. Checked on every run: a Kinoklip version that
# changed them gets a clear message, never a wrong picture.
REQUIRED = {"session.info": set(), "frame.export": {"at", "file"}}


class StillError(Exception):
    """A problem to show to the person as it is."""


def check_api():
    offered = {
        c.get("name"): {p.get("name") for p in c.get("parameters", [])}
        for c in kinoklip.call("kk.commands").get("commands", [])
    }
    for command, parameters in REQUIRED.items():
        if command not in offered:
            raise StillError("This Kinoklip version has no command \"%s\"." % command)
        missing = parameters - offered[command]
        if missing:
            raise StillError("The Kinoklip command \"%s\" no longer takes: %s."
                             % (command, ", ".join(sorted(missing))))


def png_size(path):
    with open(path, "rb") as f:
        head = f.read(24)
    if len(head) < 24 or head[:8] != b"\x89PNG\r\n\x1a\n" or head[12:16] != b"IHDR":
        raise StillError("Kinoklip did not write a valid PNG file.")
    return struct.unpack(">II", head[16:24])


def record_timecode(frame, fps, folder):
    """The timecode the window shows: frame.export counts from 00:00:00:00, a timeline usually
    starts at 01:00:00:00. The start is only offered in the OpenTimelineIO export. Used for the file
    name alone, so None (any problem) is no error."""
    try:
        path = os.path.join(folder, "timeline.otio")
        kinoklip.call("export.otio", file=path)
        with open(path, encoding="utf-8") as f:
            start = json.load(f)["global_start_time"]["value"]
        total, rate = frame + int(start), max(1, int(fps + 0.5))  # Kinoklip counts non-drop-frame
        seconds = total // rate
        return "%02d:%02d:%02d:%02d" % (seconds // 3600, seconds // 60 % 60, seconds % 60, total % rate)
    except Exception:
        return None


def capture(folder):
    """Renders the frame at the playhead to <folder>/frame.png and describes it."""
    check_api()
    info = kinoklip.call("session.info")
    frame = (info.get("playhead") or {}).get("frame")
    if info.get("mode") != "live" or not isinstance(frame, int):
        raise StillError("Kinoklip did not tell where the playhead is.")
    target = os.path.join(folder, "frame.png")
    try:
        done = kinoklip.call("frame.export", at=frame, file=target)
    except kinoklip.CommandError as e:
        if e.code == "empty_timeline":
            raise StillError("The timeline is empty: there is no frame to export.")
        if e.code == "out_of_range":
            raise StillError("There is no picture at the playhead: it is after the last clip.")
        raise
    if done.get("frame") != frame:
        raise StillError("Kinoklip rendered frame %s instead of frame %d." % (done.get("frame"), frame))
    width, height = png_size(target)
    if (width, height) != (done.get("width"), done.get("height")):
        raise StillError("The picture does not have the size Kinoklip reported.")
    return {
        "ok": True,
        "file": target,
        "frame": frame,
        "timecode": record_timecode(frame, info.get("fps") or 0, folder) or done.get("timecode", ""),
        "width": width,
        "height": height,
        "timeline": info.get("activeTimelineName") or "",
        "project": info.get("project") or "",
        "project_name": info.get("name") or "",
    }


def message_of(error):
    if isinstance(error, kinoklip.CommandError):
        return "%s (%s)" % (error.message, error.code)
    return str(error) or type(error).__name__


def run_for_module(folder):
    """Bridge mode: the outcome, good or bad, is result.json (written in one step)."""
    open(os.path.join(folder, "started"), "w").close()
    try:
        result = capture(folder)
    except Exception as e:  # every problem must reach the window that waits for result.json
        result = {"ok": False, "error": message_of(e)}
    part = os.path.join(folder, "result.part")
    with open(part, "w", encoding="utf-8") as f:
        json.dump(result, f)
    os.replace(part, os.path.join(folder, "result.json"))
    kinoklip.log(result.get("error") or "Rendered frame %d." % result["frame"])
    return 0 if result["ok"] else 1


def default_name(result):
    stem = result["timeline"] or result["project_name"] or "Still"
    stem = re.sub(r'[/\\:*?"<>|\x00-\x1f]+', "_", stem).strip(" .") or "Still"
    return "%s_%s.png" % (stem, re.sub(r"[^0-9]+", "-", result["timecode"]))


def run_alone():
    with tempfile.TemporaryDirectory(prefix="kstill-") as folder:
        result = capture(folder)
        start = os.path.dirname(result["project"]) if result["project"] else os.path.expanduser("~")
        command = ["zenity", "--file-selection", "--save", "--title=Export Current Frame as Still",
                   "--file-filter=PNG picture | *.png",
                   "--filename=" + os.path.join(start, default_name(result))]
        try:
            answer = subprocess.run(command, stdin=subprocess.DEVNULL, stdout=subprocess.PIPE,
                                    stderr=subprocess.DEVNULL, text=True)
        except OSError:
            raise StillError("zenity is missing, so no save window can be shown.")
        path = answer.stdout.rstrip("\n")
        if answer.returncode != 0 or not path:
            kinoklip.log("Cancelled.")
            return 0
        if not path.lower().endswith(".png"):
            path += ".png"
            if os.path.exists(path):  # zenity asked about the name without the suffix
                raise StillError("%s exists already; nothing was written." % path)
        shutil.copyfile(result["file"], path)
        kinoklip.log("Saved frame %s (%d x %d) as %s"
                     % (result["timecode"], result["width"], result["height"], path))
    return 0


def main():
    folder = os.environ.get("KSTILL_DIR", "")
    if folder:
        return run_for_module(folder)
    try:
        return run_alone()
    except (StillError, kinoklip.CommandError, OSError) as e:
        kinoklip.log("Not exported: " + message_of(e))
        return 1


if __name__ == "__main__":
    sys.exit(main())
