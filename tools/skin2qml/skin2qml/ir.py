# Copyright (C) 2026 Team Kodi
# This file is part of Kodi - https://kodi.tv
#
# SPDX-License-Identifier: GPL-2.0-or-later
# See LICENSES/README.md for more information.

"""Window XML (includes resolved) -> intermediate tree.

Reads each control the way guilib/GUIControlFactory.cpp does: positions and
sizes, labels, textures, colours, animations (VisibleEffect.cpp) and the
type-specific tags. Conditions and labels stay strings for Kodi to evaluate.
"""

import math
import re

from .includes import COND_TAG

CONTROL_TYPES = {
    "button", "colorbutton", "edit", "epggrid", "fadelabel", "fixedlist", "gamecontroller",
    "gamecontrollerlist", "gamewindow", "group", "grouplist", "image", "label", "list", "mover",
    "multiimage", "panel", "progress", "radiobutton", "ranges", "renderaddon", "resize", "rss",
    "scrollbar", "slider", "sliderex", "spincontrol", "spincontrolex", "textbox", "togglebutton",
    "videowindow", "visualisation", "wraplist",
}
CONTAINER_TYPES = {"list", "panel", "fixedlist", "wraplist"}
GROUP_TYPES = {"group", "grouplist"}
DRAWN_BY_KODI = {"videowindow", "visualisation", "gamewindow", "renderaddon"}

# tags read by the factory that the QML ignores (behaviour stays in guilib)
BEHAVIOUR_TAGS = {
    "onup", "ondown", "onleft", "onright", "onnext", "onprev", "onback", "oninfo", "onclick",
    "onfocus", "onunfocus", "altclick", "ontextchange", "defaultcontrol", "pagecontrol",
    "content", "action", "movingspeed", "hitrect", "hitrectcolor", "preloaditems", "viewtype",
    "allowhiddenfocus", "focusedlayout", "itemlayout", "control", "description", "depth",
    "camera", "nested", "include", "param", "posx", "posy", "left", "right", "top", "bottom",
    "centerleft", "centerright", "centertop", "centerbottom", "width", "height", "visible",
    "animation", "id", "type", "enable", "colordiffuse", "haspath", "urlset", "tagset",
    "renderfocusedlast", "info2", "subtype", "range", "reverse", "showonepage", "password",
    "timeblocks", "minspertimeblock", "rulerunit", "rulerlayout", "channellayout",
    "focusedchannellayout", "programmelayout", "focusedprogrammelayout", "rulerdatelayout",
    "progresstexture", "scrolltime", "autoscroll", "videofilter", "stretchmode", "rotation",
    "controllerid", "controlleraddress", "controllerdiffuse", "portaddress",
    "peripherallocation", "imagefilter", "diffusefilter", "hinttext",
}


def parse_position(text, parent_size):
    """CGUIControlFactory::ParsePosition (strtod with 'r' and '%' suffixes)."""
    if text is None:
        return 0.0
    m = re.match(r"\s*([-+]?(?:\d+\.?\d*|\.\d+)(?:[eE][-+]?\d+)?)(.?)", text)
    if not m:
        return 0.0
    value = float(m.group(1))
    if m.group(2) == "r":
        value = parent_size - value
    elif m.group(2) == "%":
        value = value * parent_size / 100.0
    return value


def atof(text):
    if text is None:
        return 0.0
    m = re.match(r"\s*([-+]?(?:\d+\.?\d*|\.\d+)(?:[eE][-+]?\d+)?)", text)
    return float(m.group(1)) if m else 0.0


def atoi(text):
    if text is None:
        return 0
    m = re.match(r"\s*([-+]?\d+)", text)
    return int(m.group(1)) if m else 0


def get_bool(node, tag, default):
    """XMLUtils::GetBoolean."""
    n = node.first(tag)
    if n is None or n.text is None:
        return default
    v = n.text.lower()
    if v in ("off", "no", "disabled", "false", "0"):
        return False
    return True


def is_natural_number(s):
    s = s.strip()
    return bool(s) and s.isdigit()


class Ctx:
    def __init__(self, skin, report, window):
        self.skin = skin
        self.report = report
        self.window = window

    def unsupported(self, what):
        self.report.setdefault("unsupported", {}).setdefault(what, 0)
        self.report["unsupported"][what] += 1


class Control:
    def __init__(self, ctype):
        self.type = ctype
        self.id = 0
        self.x = self.y = self.w = self.h = 0.0
        self.props = {}
        self.children = []
        self.layouts = []          # containers: Layout objects
        self.load_conditions = []  # include conditions evaluated once at window load
        self.in_layout = False
        self.container_id = 0


class Layout:
    def __init__(self, focused, w, h, condition, load_conditions, controls, info_update=0):
        self.info_update = info_update
        self.focused = focused
        self.w = w
        self.h = h
        self.condition = condition
        self.load_conditions = load_conditions
        self.controls = controls


class Cond:
    """Controls created only if the include condition holds at window load."""

    def __init__(self, condition, items):
        self.condition = condition
        self.items = items


class Window:
    def __init__(self):
        self.props = {}
        self.controls = []
        self.width = 0
        self.height = 0


# --- reading children through <__cond> wrappers ------------------------------


def flatten_props(node, conds=()):
    """Child elements of node with the include conditions they depend on, in document
    order, descending into <__cond> wrappers."""
    out = []
    for c in node.children:
        if c.tag == COND_TAG:
            out.extend(flatten_props(c, conds + (c.get("condition"),)))
        else:
            out.append((c, conds))
    return out


class View:
    """A control node seen as guilib sees it for one combination of include conditions:
    the child elements whose conditions are all assumed true."""

    def __init__(self, node, chosen):
        self.node = node
        self.tag = node.tag
        self.attrib = node.attrib
        self.text = node.text
        self.children = []
        for c, conds in flatten_props(node):
            if all(chosen.get(x, True) for x in conds):
                self.children.append(c)

    def get(self, name, default=None):
        return self.node.get(name, default)

    def first(self, tag):
        for c in self.children:
            if c.tag == tag:
                return c
        return None

    def all(self, tag):
        return [c for c in self.children if c.tag == tag]

    def child_text(self, tag):
        n = self.first(tag)
        if n is None:
            return None
        if n.text is not None:
            return n.text
        if n.children:
            return n.children[0].tag
        return ""


# --- position / size (GetDimensions) ------------------------------------------


def get_position(node, tag, parent_size):
    n = node.first(tag)
    if n is None or not n.has_first_child() or n.text is None:
        return None
    return parse_position(n.text, parent_size)


def get_dimension(node, tag, parent_size):
    """-> (value, min, is_auto) or None"""
    n = node.first(tag)
    if n is None or n.text is None:
        return None
    if n.text[:4].lower() == "auto":
        value = parse_position(n.get("max"), parent_size)
        mn = parse_position(n.get("min"), parent_size)
        if not mn:
            mn = 1
        return value, mn, True
    return parse_position(n.text, parent_size), 0.0, False


def get_dimensions(node, left_tag, right_tag, cl_tag, cr_tag, w_tag, parent_size):
    """-> (ok, left, width, min_width, auto)"""
    left = 0.0
    width = 0.0
    min_w = 0.0
    auto = False
    center = 0.0
    right = 0.0
    v = get_position(node, left_tag, parent_size)
    has_left = v is not None
    if has_left:
        left = v
    v = get_position(node, cl_tag, parent_size)
    has_center = v is not None
    if has_center:
        center = v
    else:
        v = get_position(node, cr_tag, parent_size)
        if v is not None:
            center = parent_size - v
            has_center = True
    v = get_position(node, right_tag, parent_size)
    has_right = v is not None
    if has_right:
        right = parent_size - v
    d = get_dimension(node, w_tag, parent_size)
    has_width = d is not None
    if has_width:
        width, min_w, auto = d

    if not has_left:
        if has_center:
            if has_width:
                left = center - width / 2
                has_left = True
            elif has_right:
                width = (right - center) * 2
                left = right - width
                has_left = True
        elif has_right:
            if has_width:
                left = right - width
                has_left = True
    if not has_width:
        if has_right:
            width = max(0.0, right - left)
            has_left = True
            has_width = True
        elif has_center:
            if has_left:
                width = max(0.0, (center - left) * 2)
                has_width = True
            elif 0 < center < parent_size:
                width = max(0.0, min(parent_size - center, center) * 2)
                left = center - width / 2
                has_left = True
                has_width = True
        elif has_left:
            width = max(0.0, parent_size - left)
            has_width = True
    return has_left and has_width, left, width, min_w, auto


def get_rect(node, ctype, pw, ph, inside_container, align):
    ok, x, w, min_w, auto_w = get_dimensions(node, "left", "right", "centerleft", "centerright",
                                             "width", pw)
    if not ok:
        v = get_position(node, "posx", pw)
        if v is not None:
            x = v
            if not inside_container and ctype == "label" and align == "right":
                x -= w
        if not w:
            w = max(pw - x, 0.0)
    ok, y, h, min_h, auto_h = get_dimensions(node, "top", "bottom", "centertop", "centerbottom",
                                             "height", ph)
    if not ok:
        v = get_position(node, "posy", ph)
        if v is not None:
            y = v
        if not h:
            h = max(ph - y, 0.0)
    return x, y, w, h, (min_w if auto_w else None), (min_h if auto_h else None)


# --- labels, colours, textures ------------------------------------------------


def label_text(text):
    """A label as CGUIInfoLabel gets it: a natural number is a localized string id."""
    if text is None:
        return ""
    if is_natural_number(text):
        return "$LOCALIZE[%d]" % int(text)
    return text


def get_info_labels(node, tag="label"):
    """CGUIControlFactory::GetInfoLabels -> [(label, fallback)]"""
    num = node.child_text("number")
    if num is not None:
        return [(str(atoi(num)), "")]
    labels = []
    for n in node.all(tag):
        if n.text is None or n.text == "":
            continue
        fb = n.get("fallback", "")
        labels.append((label_text(n.text), label_text(fb) if fb else ""))
    infos = node.all("info")
    if infos:
        fallback = labels[0][0] if labels else ""
        labels = []
        for n in infos:
            if n.text is not None:
                labels.append(("$INFO[%s]" % n.text, fallback))
    return labels


def get_string_label(node, tag):
    """CGUIControlFactory::GetString for labels: localized if numeric."""
    t = node.child_text(tag)
    if t is None:
        return None
    return label_text(t)


def color_spec(text):
    """A colour as CGUIInfoColor parses it: '' (none), a hex/named colour, or an info label."""
    if text is None or text == "":
        return ""
    low = text.lower()
    if low.startswith("$var[") or low.startswith("$info["):
        return text
    t = text.lstrip("= ")
    if "." in t or "(" in t:
        return "$INFO[%s]" % t
    return t


def get_color(node, tag):
    n = node.first(tag)
    if n is None or n.text is None:
        return None
    return color_spec(n.text)


def rect4(text):
    parts = text.split(",")
    if len(parts) == 1:
        v = atof(parts[0])
        return [v, v, v, v]
    if len(parts) == 4:
        return [atof(p) for p in parts]
    return [0, 0, 0, 0]


def get_texture(node, tag):
    n = node.first(tag)
    if n is None:
        return None
    t = {"src": n.text if n.text is not None else (n.children[0].tag if n.children else "")}
    if n.get("border") is not None:
        t["border"] = rect4(n.get("border"))
        if (n.get("infill") or "").lower() == "false":
            t["infill"] = False
    if (n.get("flipx") or "").lower() == "true":
        t["flipX"] = True
    if (n.get("flipy") or "").lower() == "true":
        t["flipY"] = True
    if n.get("diffuse"):
        t["mask"] = n.get("diffuse")
    if n.get("colordiffuse"):
        t["diffuse"] = color_spec(n.get("colordiffuse"))
    if (n.get("background") or "")[:4].lower() == "true":
        t["background"] = True
    return t


def get_info_texture(node, tag):
    """GetInfoTexture: texture attributes from the tag, file from its info label."""
    t = get_texture(node, tag)
    if t is None:
        return None
    labels = get_info_labels(node, tag)
    if labels:
        t["src"], fb = labels[0]
        if fb:
            t["fallback"] = fb
    else:
        t["src"] = ""
    return t


def get_aspect(node):
    n = node.first("aspectratio")
    if n is None or n.text is None:
        return None
    a = {"aspect": n.text.strip().lower()}
    if a["aspect"] not in ("keep", "scale", "center", "stretch"):
        a["aspect"] = "stretch"
    al = (n.get("align") or "").lower()
    if al in ("left", "center", "right"):
        a["alignX"] = {"left": -1, "center": 0, "right": 1}[al]
    al = (n.get("aligny") or "").lower()
    if al in ("top", "center", "bottom"):
        a["alignY"] = {"top": -1, "center": 0, "bottom": 1}[al]
    return a


def get_align(node, tag="align"):
    n = node.first(tag)
    if n is None or n.text is None:
        return None
    v = n.text
    if v in ("right", "bottom"):
        return "right"
    if v == "center":
        return "center"
    if v == "justify":
        return "justify"
    return "left"


def get_aligny(node):
    n = node.first("aligny")
    if n is None or n.text is None:
        return None
    return n.text


def get_visible(node):
    conds = []
    for v in node.all("visible"):
        if v.has_first_child():
            conds.append(v.text if v.text is not None else v.children[0].tag)
    if not conds:
        return None
    if len(conds) == 1:
        return conds[0]
    return "[" + "] + [".join(conds) + "]"


# --- animations ----------------------------------------------------------------

ANIM_TYPES = {
    "visible": "visible", "hidden": "hidden", "focus": "focus", "unfocus": "unfocus",
    "windowopen": "windowopen", "windowclose": "windowclose",
}
NEGATIVE_TYPES = {"hidden", "unfocus", "windowclose"}


def _tween(node):
    t = {}
    tween = (node.get("tween") or "").lower()
    if tween in ("linear", "quadratic", "cubic", "sine", "back", "circle", "bounce", "elastic"):
        t["tween"] = tween
        easing = (node.get("easing") or "").lower()
        if easing in ("in", "out", "inout"):
            t["easing"] = easing
    accel = atof(node.get("acceleration"))
    if "tween" not in t and accel:
        t["tween"] = "quadratic"
        t["easing"] = "in"
        t["accel"] = accel
    return t


def _pair(text, default):
    if text is None:
        return default
    parts = text.split(",")
    x = atof(parts[0]) if parts else default[0]
    y = atof(parts[1]) if len(parts) > 1 else default[1]
    return [x, y]


def _effect(kind, node, rect, anim_type):
    """CAnimEffect and subclasses; rect = (x1, y1, x2, y2) of the control in its parent."""
    e = {"e": kind, "delay": int(atof(node.get("delay"))), "time": int(atof(node.get("time")))}
    e.update(_tween(node))
    if kind in ("fade", "fadediffuse"):
        reverse = anim_type in NEGATIVE_TYPES
        if kind == "fade":
            start = 100.0 if reverse else 0.0
            end = 0.0 if reverse else 100.0
            if node.get("start") is not None:
                start = atof(node.get("start"))
            if node.get("end") is not None:
                end = atof(node.get("end"))
            e["start"] = min(max(start, 0.0), 100.0)
            e["end"] = min(max(end, 0.0), 100.0)
        else:
            e["e"] = "fadediffuse"
            e["startColor"] = color_spec(node.get("start")) if node.get("start") else "FFFFFFFF"
            e["endColor"] = color_spec(node.get("end")) if node.get("end") else "FFFFFFFF"
    elif kind == "slide":
        e["start"] = _pair(node.get("start"), [0.0, 0.0])
        e["end"] = _pair(node.get("end"), [0.0, 0.0])
    elif kind in ("rotate", "rotatex", "rotatey"):
        e["start"] = -atof(node.get("start"))
        e["end"] = -atof(node.get("end"))
        c = node.get("center")
        if c is not None and c.lower() == "auto":
            e["center"] = "auto"
        else:
            e["center"] = _pair(c, [0.0, 0.0])
    elif kind == "zoom":
        x1, y1, x2, y2 = rect
        w = max(x2 - x1, 0.001)
        h = max(y2 - y1, 0.001)
        rw = x2 - x1
        rh = y2 - y1
        sx = sy = ex = ey = 100.0
        spx, spy, epx, epy = x1, y1, x1, y1
        s = node.get("start")
        if s is not None:
            p = s.split(",")
            if len(p) == 1:
                sx = sy = parse_position(p[0], rw)
            elif len(p) == 2:
                sx = parse_position(p[0], rw)
                sy = parse_position(p[1], rh)
            elif len(p) == 4:
                spx = parse_position(p[0], rw)
                spy = parse_position(p[1], rh)
                sx = parse_position(p[2], rw) * 100.0 / w
                sy = parse_position(p[3], rh) * 100.0 / h
        en = node.get("end")
        if en is not None:
            p = en.split(",")
            if len(p) == 1:
                ex = ey = parse_position(p[0], rw)
            elif len(p) == 2:
                ex = parse_position(p[0], rw)
                ey = parse_position(p[1], rh)
            elif len(p) == 4:
                epx = parse_position(p[0], rw)
                epy = parse_position(p[1], rh)
                ex = parse_position(p[2], rw) * 100.0 / w
                ey = parse_position(p[3], rh) * 100.0 / h
        cx = cy = 0.0
        c = node.get("center")
        if c is not None:
            if c.lower() == "auto":
                e["center"] = "auto"
            else:
                p = c.split(",")
                if len(p) > 1:
                    cy = parse_position(p[1], rh)
                if p:
                    cx = parse_position(p[0], rw)
        else:
            if sx:
                scale = ex / sx
                if scale != 1:
                    cx = (epx - scale * spx) / (1 - scale)
            if sy:
                scale = ey / sy
                if scale != 1:
                    cy = (epy - scale * spy) / (1 - scale)
        e["start"] = [sx, sy]
        e["end"] = [ex, ey]
        if e.get("center") != "auto":
            e["center"] = [cx, cy]
    else:
        return None
    return e


def parse_animation(node, rect, load_conds=()):
    """CAnimation::Create -> dict, or None if Kodi would drop it."""
    if not node.has_first_child():
        return None
    a = {}
    cond = node.get("condition")
    if cond is not None:
        a["cond"] = cond
    if (node.get("reversible") or "").lower() == "false":
        a["reversible"] = False
    effect_nodes = node.all("effect")
    if effect_nodes:
        type_text = node.get("type", "")
    else:
        type_text = node.text if node.text is not None else node.children[0].tag
    tlow = type_text.strip().lower()
    atype = "conditional"
    if tlow.startswith("visible"):
        atype = "visible"
    elif tlow in ANIM_TYPES:
        atype = ANIM_TYPES[tlow]
    if atype == "conditional":
        if cond is None or cond.strip() == "":
            return None
        if (node.get("pulse") or "").lower() == "true":
            a["repeat"] = "pulse"
        if (node.get("loop") or "").lower() == "true":
            a["repeat"] = "loop"
    a["type"] = atype
    effects = []
    if not effect_nodes:
        e = _effect((node.get("effect") or "").lower(), node, rect, atype)
        if e:
            effects.append(e)
    for en in effect_nodes:
        e = _effect((en.get("type") or "").lower(), en, rect, atype)
        if e:
            effects.append(e)
    a["effects"] = effects
    if load_conds:
        a["loadCond"] = _and(load_conds)
    return a


def _and(conds):
    conds = [c for c in conds if c]
    if len(conds) == 1:
        return conds[0]
    return "[" + "] + [".join(conds) + "]"


def get_animations(view, rect, cond_of):
    anims = []
    for n in view.all("animation"):
        a = parse_animation(n, rect, cond_of.get(id(n), ()))
        if a is None:
            continue
        anims.append(a)
        if n.text is not None and n.text.strip().lower() == "visiblechange" and not n.all("effect"):
            hidden = n.clone()
            hidden.text = "hidden"
            s, e = n.get("start"), n.get("end")
            if s is not None and e is not None:
                hidden.attrib["end"], hidden.attrib["start"] = s, e
            elif s is not None:
                hidden.attrib["end"] = s
            elif e is not None:
                hidden.attrib["start"] = e
            a2 = parse_animation(hidden, rect, cond_of.get(id(n), ()))
            if a2:
                anims.append(a2)
    return anims


def anim_total_time(anims):
    total = 0
    for a in anims:
        for e in a["effects"]:
            total = max(total, e["delay"] + e["time"])
    return total
