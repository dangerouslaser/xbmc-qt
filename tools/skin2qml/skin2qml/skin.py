# Copyright (C) 2026 Team Kodi
# This file is part of Kodi - https://kodi.tv
#
# SPDX-License-Identifier: GPL-2.0-or-later
# See LICENSES/README.md for more information.

"""A Kodi skin on disk: resolution, includes, colours, strings, fonts, windows."""

import os
import re
import struct

from . import ftmetrics, xmltree
from .includes import Includes


def _parse_colors(path, colors):
    if not os.path.exists(path):
        return
    root = xmltree.parse_file(path)
    if root.tag != "colors":
        return
    for c in root.all("color"):
        name = c.get("name")
        if name is None or c.text is None:
            continue
        colors[name] = parse_hex(c.text)


def parse_hex(text):
    """sscanf("%x"): leading hex digits, 0 if none."""
    m = re.match(r"\s*(?:0[xX])?([0-9a-fA-F]+)", text)
    if not m:
        return 0
    return int(m.group(1)[-8:], 16)


def color_hex(value):
    return "%08X" % (value & 0xFFFFFFFF)


def _po_unquote(s):
    s = s.strip()
    if len(s) >= 2 and s[0] == '"' and s[-1] == '"':
        s = s[1:-1]
    out = []
    i = 0
    while i < len(s):
        c = s[i]
        if c == "\\" and i + 1 < len(s):
            n = s[i + 1]
            out.append({"n": "\n", "t": "\t", '"': '"', "\\": "\\"}.get(n, n))
            i += 2
            continue
        out.append(c)
        i += 1
    return "".join(out)


def parse_po(path, strings):
    """msgctxt "#123" -> msgid (the English text)."""
    if not os.path.exists(path):
        return
    ctx = None
    field = None
    msgid = []
    with open(path, encoding="utf-8") as f:
        lines = f.read().splitlines()

    def flush():
        if ctx is not None and ctx.startswith("#"):
            try:
                strings[int(ctx[1:])] = "".join(msgid)
            except ValueError:
                pass

    for line in lines:
        line = line.strip()
        if line.startswith("msgctxt"):
            flush()
            ctx = _po_unquote(line[len("msgctxt"):])
            msgid = []
            field = "ctx"
        elif line.startswith("msgid"):
            msgid = [_po_unquote(line[len("msgid"):])]
            field = "id"
        elif line.startswith("msgstr"):
            field = "str"
        elif line.startswith('"'):
            if field == "id":
                msgid.append(_po_unquote(line))
        elif not line:
            pass
    flush()


def ttf_metrics(path):
    """Font metrics guilib uses, in units of the em: cell ascender/descender
    (max of bbox and hhea, as GUIFontTTF), and the hhea line height."""
    with open(path, "rb") as f:
        data = f.read()
    num_tables = struct.unpack(">H", data[4:6])[0]
    tables = {}
    for i in range(num_tables):
        tag, _, off, length = struct.unpack(">4sIII", data[12 + 16 * i:28 + 16 * i])
        tables[tag.decode("latin-1")] = (off, length)
    hoff = tables["head"][0]
    upem = struct.unpack(">H", data[hoff + 18:hoff + 20])[0]
    xmin, ymin, xmax, ymax = struct.unpack(">hhhh", data[hoff + 36:hoff + 44])
    hh = tables["hhea"][0]
    asc, desc, gap = struct.unpack(">hhh", data[hh + 4:hh + 10])
    return {
        "unitsPerEm": upem,
        "cellAscender": max(ymax, asc) / upem,
        "cellDescender": min(ymin, desc) / upem,
        "ascender": asc / upem,
        "descender": desc / upem,
        "lineHeight": (asc - desc + gap) / upem,
    }


class Skin:
    def __init__(self, skin_dir, kodi_root, log=None, screen_height=1080):
        self.dir = os.path.abspath(skin_dir)
        self.kodi_root = os.path.abspath(kodi_root)
        self.log = log if log is not None else []
        addon = xmltree.parse_file(os.path.join(self.dir, "addon.xml"))
        self.id = addon.get("id", os.path.basename(self.dir))
        self.resolutions = []
        self.default_res = None
        for ext in addon.all("extension"):
            if ext.get("point") != "xbmc.gui.skin":
                continue
            for res in ext.all("res"):
                r = {
                    "width": int(res.get("width", "1280")),
                    "height": int(res.get("height", "720")),
                    "aspect": res.get("aspect", ""),
                    "folder": res.get("folder", ""),
                    "default": res.get("default", "false").lower() == "true",
                }
                self.resolutions.append(r)
                if r["default"]:
                    self.default_res = r
        if self.default_res is None:
            if not self.resolutions:
                raise ValueError("%s: no <res> in addon.xml" % self.dir)
            self.default_res = self.resolutions[0]
        self.res = self.default_res
        self.width = self.res["width"]
        self.height = self.res["height"]
        self.xml_dir = os.path.join(self.dir, self.res["folder"])

        self.screen_height = screen_height
        self.includes = Includes(self.skin_path, self.log, self._load_condition)
        self.includes.load(self.skin_path("Includes.xml"))

        self.colors = {}
        _parse_colors(os.path.join(self.kodi_root, "system", "colors.xml"), self.colors)
        _parse_colors(os.path.join(self.dir, "colors", "defaults.xml"), self.colors)

        self.strings = {}
        parse_po(os.path.join(self.kodi_root, "addons", "resource.language.en_gb", "resources",
                              "strings.po"), self.strings)
        parse_po(os.path.join(self.dir, "language", "resource.language.en_gb", "strings.po"),
                 self.strings)

        self.fonts = {}
        self._load_fonts()

    def _load_condition(self, expr):
        """The few conditions skins put on include files, evaluated for the screen
        the converted skin is meant for."""
        m = re.fullmatch(r"\s*Integer\.(IsGreater|IsGreaterOrEqual|IsLess|IsLessOrEqual|IsEqual)"
                         r"\(System\.Screen(Height|Width),\s*(\d+)\)\s*", expr, re.I)
        if not m:
            return None
        value = self.screen_height if m.group(2).lower() == "height" else self.screen_height * 16 // 9
        n = int(m.group(3))
        op = m.group(1).lower()
        return {"isgreater": value > n, "isgreaterorequal": value >= n, "isless": value < n,
                "islessorequal": value <= n, "isequal": value == n}[op]

    def skin_path(self, name):
        path = os.path.join(self.xml_dir, name)
        if os.path.exists(path):
            return path
        lower = os.path.join(self.xml_dir, name.lower())
        if os.path.exists(lower):
            return lower
        return os.path.join(self.dir, self.default_res["folder"], name)

    def media_dir(self):
        return os.path.join(self.dir, "media")

    def color(self, name):
        """CGUIColorManager::GetColor."""
        n = name.lstrip("= ")
        if n in self.colors:
            return self.colors[n]
        return parse_hex(n)

    def localize(self, num):
        return self.strings.get(int(num), "")

    def font_file(self, filename):
        for d in (os.path.join(self.dir, "fonts"),
                  os.path.join(self.kodi_root, "media", "Fonts")):
            p = os.path.join(d, filename)
            if os.path.exists(p):
                return p
        return None

    def _load_fonts(self):
        path = self.skin_path("Font.xml")
        if not os.path.exists(path):
            self.log.append("no Font.xml")
            return
        root = xmltree.parse_file(path)
        fontsets = root.all("fontset")
        chosen = None
        for fs in fontsets:
            if fs.get("id", "").lower() == "default":
                chosen = fs
                break
        if chosen is None and fontsets:
            chosen = fontsets[0]
        if chosen is None:
            return
        for f in chosen.all("font"):
            name = f.child_text("name") or ""
            filename = f.child_text("filename") or ""
            if not name or not filename.lower().endswith(".ttf"):
                continue
            style = (f.child_text("style") or "").split()
            entry = {
                "file": filename,
                "size": _int(f.child_text("size"), 20),
                "style": " ".join(style),
                "linespacing": _float(f.child_text("linespacing"), 1.0),
                "aspect": _float(f.child_text("aspect"), 1.0),
                "color": color_hex(self.color(f.child_text("color"))) if f.child_text("color") else "00000000",
                "shadow": color_hex(self.color(f.child_text("shadow"))) if f.child_text("shadow") else "00000000",
            }
            src = self.font_file(filename)
            if src is None:
                self.log.append("font file not found: %s, using arial.ttf" % filename)
                entry["file"] = "arial.ttf"
                src = self.font_file("arial.ttf")
            if src is not None:
                entry.update(ttf_metrics(src))
                spacing = ftmetrics.letter_spacing(src, entry["size"], entry["style"],
                                                   entry["aspect"] or 1.0)
                entry["letterSpacing"] = round(spacing, 3) if spacing is not None else 0.0
                adv = ftmetrics.advances(src, entry["size"], entry["style"], entry["aspect"] or 1.0)
                if adv:
                    entry["advances"] = {ch: k for ch, (k, _) in adv.items()}
            self.fonts.setdefault(name, entry)

    def variables(self):
        """Skin variables, conditions with $EXP resolved, for the fixture backend."""
        out = {}
        for name, node in self.includes.variables.items():
            values = []
            for v in node.all("value"):
                values.append({"condition": v.get("condition", ""), "value": v.text or ""})
            out[name] = values
        return out

    def window_files(self):
        out = []
        for name in sorted(os.listdir(self.xml_dir)):
            if not name.lower().endswith(".xml"):
                continue
            p = os.path.join(self.xml_dir, name)
            try:
                with open(p, "rb") as f:
                    head = f.read(4096)
            except OSError:
                continue
            m = re.search(rb"<([A-Za-z_][\w.-]*)", re.sub(rb"<\?.*?\?>|<!--.*?-->", b"", head, flags=re.S))
            if m and m.group(1).lower() == b"window":
                out.append(name)
        return out


def _int(text, default):
    if text is None:
        return default
    m = re.match(r"\s*([-+]?\d+)", text)
    return int(m.group(1)) if m else 0


def _float(text, default):
    if text is None:
        return default
    m = re.match(r"\s*([-+]?(?:\d+\.?\d*|\.\d+)(?:[eE][-+]?\d+)?)", text)
    return float(m.group(1)) if m else 0.0
