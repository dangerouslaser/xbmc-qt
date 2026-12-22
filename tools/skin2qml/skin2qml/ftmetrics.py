# Copyright (C) 2026 Team Kodi
# This file is part of Kodi - https://kodi.tv
#
# SPDX-License-Identifier: GPL-2.0-or-later
# See LICENSES/README.md for more information.

"""Glyph advances as GUIFontTTF computes them, through the system FreeType (ctypes).

GUIFontTTF loads glyphs with light hinting, makes them bolder or lighter by
emboldening the outline (SetGlyphStrength) and rounds each advance to whole
pixels. Qt lays text out with the unhinted advances; the converter gives the
QML GUIFontTTF's advances of the common characters, and a mean difference per
glyph for the others. Without FreeType both are left out.
"""

import ctypes
import ctypes.util
import math

FT_LOAD_TARGET_LIGHT = 1 << 16
FT_GLYPH_FORMAT_OUTLINE = int.from_bytes(b"outl", "big")
GLYPH_STRENGTH_BOLD = 24
GLYPH_STRENGTH_LIGHT = -48

# the characters whose advances the QML gets
CHARS = ("".join(chr(c) for c in range(32, 127)) + "".join(chr(c) for c in range(160, 256))
         + "\u2018\u2019\u201c\u201d\u2013\u2014\u2026\u2022\u20ac\u2122")

# letters weighted roughly as in UI text
SAMPLE = ("The quick brown fox jumps over the lazy dog. Settings, Movies, TV shows, Music videos, "
          "Pictures, Add-ons, Recently added (2024) 1080p 5.1 - Season 3, Episode 12")


class _Generic(ctypes.Structure):
    _fields_ = [("data", ctypes.c_void_p), ("finalizer", ctypes.c_void_p)]


class _BBox(ctypes.Structure):
    _fields_ = [("xMin", ctypes.c_long), ("yMin", ctypes.c_long),
                ("xMax", ctypes.c_long), ("yMax", ctypes.c_long)]


class _Vector(ctypes.Structure):
    _fields_ = [("x", ctypes.c_long), ("y", ctypes.c_long)]


class _SizeMetrics(ctypes.Structure):
    _fields_ = [("x_ppem", ctypes.c_ushort), ("y_ppem", ctypes.c_ushort),
                ("x_scale", ctypes.c_long), ("y_scale", ctypes.c_long),
                ("ascender", ctypes.c_long), ("descender", ctypes.c_long),
                ("height", ctypes.c_long), ("max_advance", ctypes.c_long)]


class _SizeRec(ctypes.Structure):
    _fields_ = [("face", ctypes.c_void_p), ("generic", _Generic), ("metrics", _SizeMetrics),
                ("internal", ctypes.c_void_p)]


class _Bitmap(ctypes.Structure):
    _fields_ = [("rows", ctypes.c_uint), ("width", ctypes.c_uint), ("pitch", ctypes.c_int),
                ("buffer", ctypes.c_void_p), ("num_grays", ctypes.c_ushort),
                ("pixel_mode", ctypes.c_ubyte), ("palette_mode", ctypes.c_ubyte),
                ("palette", ctypes.c_void_p)]


class _Outline(ctypes.Structure):
    _fields_ = [("n_contours", ctypes.c_short), ("n_points", ctypes.c_short),
                ("points", ctypes.c_void_p), ("tags", ctypes.c_void_p),
                ("contours", ctypes.c_void_p), ("flags", ctypes.c_int)]


class _GlyphSlotRec(ctypes.Structure):
    _fields_ = [("library", ctypes.c_void_p), ("face", ctypes.c_void_p),
                ("next", ctypes.c_void_p), ("glyph_index", ctypes.c_uint),
                ("generic", _Generic), ("metrics", ctypes.c_long * 8),
                ("linearHoriAdvance", ctypes.c_long), ("linearVertAdvance", ctypes.c_long),
                ("advance", _Vector), ("format", ctypes.c_int), ("bitmap", _Bitmap),
                ("bitmap_left", ctypes.c_int), ("bitmap_top", ctypes.c_int),
                ("outline", _Outline)]


class _FaceRec(ctypes.Structure):
    _fields_ = [("num_faces", ctypes.c_long), ("face_index", ctypes.c_long),
                ("face_flags", ctypes.c_long), ("style_flags", ctypes.c_long),
                ("num_glyphs", ctypes.c_long), ("family_name", ctypes.c_char_p),
                ("style_name", ctypes.c_char_p), ("num_fixed_sizes", ctypes.c_int),
                ("available_sizes", ctypes.c_void_p), ("num_charmaps", ctypes.c_int),
                ("charmaps", ctypes.c_void_p), ("generic", _Generic), ("bbox", _BBox),
                ("units_per_EM", ctypes.c_ushort), ("ascender", ctypes.c_short),
                ("descender", ctypes.c_short), ("height", ctypes.c_short),
                ("max_advance_width", ctypes.c_short), ("max_advance_height", ctypes.c_short),
                ("underline_position", ctypes.c_short), ("underline_thickness", ctypes.c_short),
                ("glyph", ctypes.POINTER(_GlyphSlotRec)), ("size", ctypes.POINTER(_SizeRec))]


_lib = None
_library = None


def _freetype():
    global _lib, _library
    if _lib is None:
        name = ctypes.util.find_library("freetype")
        if not name:
            _lib = False
            return None
        try:
            lib = ctypes.CDLL(name)
            handle = ctypes.c_void_p()
            if lib.FT_Init_FreeType(ctypes.byref(handle)):
                raise OSError("FT_Init_FreeType")
        except OSError:
            _lib = False
            return None
        lib.FT_MulFix.restype = ctypes.c_long
        lib.FT_MulFix.argtypes = [ctypes.c_long, ctypes.c_long]
        lib.FT_Get_Char_Index.restype = ctypes.c_uint
        _lib, _library = lib, handle
    return _lib or None


def letter_spacing(path, size, style, aspect=1.0, text=SAMPLE, qt_path=None):
    """Mean of GUIFontTTF's advance minus the unhinted advance per glyph, in pixels,
    or None without FreeType. The unhinted advances are those of qt_path (unstyled)
    when given."""
    adv = advances(path, size, style, aspect, set(text))
    if adv is None:
        return None
    if qt_path:
        lin = advances(qt_path, size, "", aspect, set(text)) or {}
        adv = {ch: (k, lin[ch][1]) for ch, (k, _) in adv.items() if ch in lin}
    pairs = [adv[ch] for ch in text if ch in adv]
    return sum(k - lin for k, lin in pairs) / len(pairs) if pairs else 0.0


def advances(path, size, style, aspect=1.0, chars=CHARS):
    """{character: (GUIFontTTF's advance, unhinted advance)} in pixels for the characters
    the font has, or None without FreeType."""
    lib = _freetype()
    if lib is None:
        return None
    face_p = ctypes.POINTER(_FaceRec)()
    if lib.FT_New_Face(_library, path.encode(), 0, ctypes.byref(face_p)):
        return None
    try:
        xdpi = int(round(72 * aspect))
        if lib.FT_Set_Char_Size(face_p, 0, int(size * 64 + 0.5), xdpi, 72):
            return None
        face = face_p.contents
        styles = style.split()
        out = {}
        for ch in sorted(chars):
            index = lib.FT_Get_Char_Index(face_p, ord(ch))
            if not index or lib.FT_Load_Glyph(face_p, index, FT_LOAD_TARGET_LIGHT):
                continue
            slot = face.glyph.contents
            if "bold" in styles or "bolditalics" in styles:
                _strength(lib, face, slot, GLYPH_STRENGTH_BOLD)
            if "lighten" in styles:
                _strength(lib, face, slot, GLYPH_STRENGTH_LIGHT)
            # MathUtils::round_int: ties round up
            out[ch] = (math.floor(slot.advance.x / 64.0 + 0.5), slot.linearHoriAdvance / 65536.0)
        return out
    finally:
        lib.FT_Done_Face(face_p)


def _strength(lib, face, slot, glyph_strength):
    """CGUIFontTTF::SetGlyphStrength (the advance part)."""
    if slot.format != FT_GLYPH_FORMAT_OUTLINE:
        return
    strength = int(lib.FT_MulFix(face.units_per_EM, face.size.contents.metrics.y_scale)
                   / glyph_strength)
    outline = ctypes.byref(slot.outline)
    before, after = _BBox(), _BBox()
    lib.FT_Outline_Get_CBox(outline, ctypes.byref(before))
    lib.FT_Outline_Embolden(outline, ctypes.c_long(strength))
    lib.FT_Outline_Get_CBox(outline, ctypes.byref(after))
    if slot.advance.x:
        slot.advance.x += after.xMax - before.xMax


FT_LOAD_NO_SCALE = 1 << 0
FT_LOAD_NO_HINTING = 1 << 1


def styled_font(src, dst, style, family):
    """Write to dst a copy of the TrueType font src whose outlines are made bolder or
    lighter as SetGlyphStrength does for style. The strength is proportional to the
    size, so one file matches GUIFontTTF at every size. Returns False when the font
    is not a static TrueType font or FreeType or fontTools is missing."""
    styles = style.split()
    strengths = ([GLYPH_STRENGTH_BOLD] if "bold" in styles or "bolditalics" in styles else []) \
        + ([GLYPH_STRENGTH_LIGHT] if "lighten" in styles else [])
    lib = _freetype()
    if lib is None or not strengths:
        return False
    try:
        from fontTools.ttLib import TTFont
        from fontTools.ttLib.tables._g_l_y_f import Glyph, GlyphCoordinates
        from fontTools.ttLib.tables import ttProgram
    except ImportError:
        return False
    font = TTFont(src)
    if "glyf" not in font or "gvar" in font:
        return False
    face_p = ctypes.POINTER(_FaceRec)()
    if lib.FT_New_Face(_library, src.encode(), 0, ctypes.byref(face_p)):
        return False
    try:
        face = face_p.contents
        glyf, hmtx = font["glyf"], font["hmtx"]
        for gid, name in enumerate(font.getGlyphOrder()):
            if lib.FT_Load_Glyph(face_p, gid, FT_LOAD_NO_SCALE | FT_LOAD_NO_HINTING):
                continue
            slot = face.glyph.contents
            outline = slot.outline
            if slot.format != FT_GLYPH_FORMAT_OUTLINE or outline.n_points <= 0:
                continue
            before, after = _BBox(), _BBox()
            lib.FT_Outline_Get_CBox(ctypes.byref(outline), ctypes.byref(before))
            for s in strengths:
                lib.FT_Outline_Embolden(ctypes.byref(outline),
                                        ctypes.c_long(int(face.units_per_EM / s)))
            lib.FT_Outline_Get_CBox(ctypes.byref(outline), ctypes.byref(after))
            n = outline.n_points
            pts = ctypes.cast(outline.points, ctypes.POINTER(_Vector))
            tags = ctypes.cast(outline.tags, ctypes.POINTER(ctypes.c_ubyte))
            ends = ctypes.cast(outline.contours, ctypes.POINTER(ctypes.c_short))
            g = Glyph()
            g.numberOfContours = outline.n_contours
            g.coordinates = GlyphCoordinates([(pts[i].x, pts[i].y) for i in range(n)])
            g.flags = bytearray(tags[i] & 1 for i in range(n))
            g.endPtsOfContours = [ends[i] for i in range(outline.n_contours)]
            g.program = ttProgram.Program()
            g.program.fromBytecode(b"")
            g.recalcBounds(glyf)
            glyf[name] = g
            adv, lsb = hmtx[name]
            if adv:
                adv += after.xMax - before.xMax
            hmtx[name] = (adv, g.xMin)
    finally:
        lib.FT_Done_Face(face_p)
    for tag in ("hdmx", "LTSH", "VDMX", "fpgm", "prep", "cvt ", "DSIG"):
        if tag in font:
            del font[tag]
    names = font["name"]
    for rec in list(names.names):
        if rec.nameID in (1, 4, 16):
            names.setName(family, rec.nameID, rec.platformID, rec.platEncID, rec.langID)
        elif rec.nameID in (3, 6):
            names.setName(family.replace(" ", ""), rec.nameID, rec.platformID,
                          rec.platEncID, rec.langID)
    font.save(dst)
    return True
