# Copyright (C) 2026 Team Kodi
# This file is part of Kodi - https://kodi.tv
#
# SPDX-License-Identifier: GPL-2.0-or-later
# See LICENSES/README.md for more information.

"""Resolved window XML -> IR (ir.Window / ir.Control / ir.Cond)."""

import itertools
import json

from . import ir
from .includes import COND_TAG
from .ir import (Control, Cond, Layout, View, Window, atof, atoi, color_spec, get_align,
                 get_aligny, get_animations, get_aspect, get_bool, get_color, get_info_labels,
                 get_info_texture, get_rect, get_string_label, get_texture, get_visible,
                 parse_animation, parse_position, rect4)

MAX_VARIANT_CONDITIONS = 8

# tags whose presence depends on an include condition and that are handled without
# building variants of the control
LOAD_CONDITIONAL_TAGS = {"control", "animation", "itemlayout", "focusedlayout", "include",
                         "param", "nested"}


class Builder:
    def __init__(self, skin, report):
        self.skin = skin
        self.report = report
        self.counts = report.setdefault("controls", {})
        self.bools = set()
        self.labels = set()

    # --- report helpers --------------------------------------------------

    def _bool(self, expr):
        if expr and expr.strip():
            self.bools.add(expr)
        return expr

    def _label(self, text):
        if text and "$" in text:
            self.labels.add(text)
        return text

    def _unsupported(self, what):
        u = self.report.setdefault("unsupported", {})
        u[what] = u.get(what, 0) + 1

    # --- window ----------------------------------------------------------

    def window(self, root):
        w = Window()
        sw, sh = self.skin.width, self.skin.height
        w.width, w.height = sw, sh
        p = w.props
        cond_of = {}
        chosen = {}
        for c, conds in ir.flatten_props(root):
            if conds:
                cond_of[id(c)] = conds
        view = View(root, chosen)
        dc = view.first("defaultcontrol")
        if dc is not None and dc.text is not None:
            p["defaultControl"] = atoi(dc.text)
        bg = view.child_text("backgroundcolor")
        if bg:
            p["backgroundColor"] = color_spec(bg)
        vis = get_visible(view)
        if vis is not None:
            p["visibleExpr"] = self._bool(vis)
        zo = view.child_text("zorder")
        if zo:
            p["zorder"] = atoi(zo)
        coords = view.first("coordinates")
        if coords is not None:
            x = y = 0.0
            for tag in ("posx", "left"):
                t = coords.child_text(tag)
                if t is not None:
                    x = atof(t)
            for tag in ("posy", "top"):
                t = coords.child_text(tag)
                if t is not None:
                    y = atof(t)
            p["posX"], p["posY"] = x, y
            origins = []
            for o in coords.all("origin"):
                origins.append({"x": parse_position(o.get("x"), sw),
                                "y": parse_position(o.get("y"), sh),
                                "cond": self._bool(o.text or "")})
            if origins:
                p["origins"] = origins
            if coords.child_text("system") is not None:
                p["system"] = get_bool(coords, "system", False)
        anims = []
        for n in view.all("animation"):
            a = parse_animation(n, (0, 0, sw, sh), cond_of.get(id(n), ()))
            if a:
                anims.append(a)
                self._anim_conds(a)
        if anims:
            p["anims"] = anims
        controls = root.first("controls")
        if controls is not None:
            w.controls = self.children(controls, sw, sh, False, 0, False)
        return w

    # --- controls --------------------------------------------------------

    def children(self, node, pw, ph, in_layout, container_id, in_grouplist):
        out = []
        for c in node.children:
            if c.tag == "control":
                out.extend(self.control(c, pw, ph, in_layout, container_id, in_grouplist))
            elif c.tag == COND_TAG:
                cond = c.get("condition")
                self._bool(cond)
                items = self.children(c, pw, ph, in_layout, container_id, in_grouplist)
                if items:
                    out.append(Cond(cond, items))
        return out

    def control(self, node, pw, ph, in_layout, container_id, in_grouplist):
        variant_conds = []
        for c, conds in ir.flatten_props(node):
            if conds and c.tag not in LOAD_CONDITIONAL_TAGS:
                for cond in conds:
                    if cond not in variant_conds:
                        variant_conds.append(cond)
        if not variant_conds:
            ctl = self.control_variant(node, {}, pw, ph, in_layout, container_id, in_grouplist)
            return [ctl] if ctl else []
        if len(variant_conds) > MAX_VARIANT_CONDITIONS:
            self._unsupported("more than %d include conditions on one control"
                              % MAX_VARIANT_CONDITIONS)
            variant_conds = variant_conds[:MAX_VARIANT_CONDITIONS]
        for c in variant_conds:
            self._bool(c)
        # one control per distinct result, created when its minimised condition holds
        groups = {}
        order = []
        for n, values in enumerate(itertools.product((True, False), repeat=len(variant_conds))):
            chosen = dict(zip(variant_conds, values))
            ctl = self.control_variant(node, chosen, pw, ph, in_layout, container_id,
                                       in_grouplist)
            key = _signature(ctl) if ctl is not None else None
            if key not in groups:
                groups[key] = (ctl, [])
                order.append(key)
            groups[key][1].append(n)
        out = []
        size = len(variant_conds)
        for key in order:
            ctl, minterms = groups[key]
            if ctl is None:
                continue
            if len(groups) == 1:
                return [ctl]
            # itertools.product counts True as bit 0, so variable i is bit (size-1-i) inverted
            terms = _minimise([(~m) & ((1 << size) - 1) for m in minterms], size)
            out.append(Cond(_sum_of_products(terms, variant_conds), [ctl]))
        return out

    def control_variant(self, node, chosen, pw, ph, in_layout, container_id, in_grouplist):
        v = View(node, chosen)
        ctype = node.get("type")
        if ctype is None:
            ctype = v.child_text("type") or ""
        ctype = ctype.lower()
        if ctype not in ir.CONTROL_TYPES:
            ctype_key = ctype or "(none)"
            self._unsupported("control type " + ctype_key)
            ctl = Control("unknown")
            ctl.props["unknownType"] = ctype_key
        else:
            ctl = Control(ctype)
        self.counts[ctype or "(none)"] = self.counts.get(ctype or "(none)", 0) + 1

        cond_of = {}
        for c, conds in ir.flatten_props(node):
            if conds:
                cond_of[id(c)] = tuple(x for x in conds if x not in chosen)

        idattr = node.get("id")
        ctl.id = atoi(idattr) if idattr is not None else atoi(v.child_text("id"))
        if in_layout:
            ctl.id = 0
        ctl.in_layout = in_layout
        ctl.container_id = container_id

        align = get_align(v)
        x, y, w, h, min_w, min_h = get_rect(v, ctype, pw, ph, in_layout, align)
        ctl.x, ctl.y, ctl.w, ctl.h = x, y, w, h
        p = ctl.props
        if min_w is not None:
            p["minWidth"] = min_w
            p["maxWidth"] = w
            p["autoWidth"] = True
        if min_h is not None:
            p["minHeight"] = min_h
            p["maxHeight"] = h
            p["autoHeight"] = True

        vis = get_visible(v)
        if vis is not None and vis.strip().lower() != "true":
            p["visibleExpr"] = self._bool(vis) if vis.strip() else ""
            if vis.strip().lower() == "false":
                p["visibleExpr"] = "false"
        en = v.child_text("enable")
        if en:
            p["enableExpr"] = self._bool(en)
        rect = (x, y, x + w, y + h)
        anims = get_animations(v, rect, cond_of)
        for a in anims:
            self._anim_conds(a)
        if anims:
            p["anims"] = anims
        cd = get_color(v, "colordiffuse")
        if cd:
            p["colorDiffuse"] = cd

        handler = getattr(self, "t_" + ctl.type, None)
        if ctl.type in ir.DRAWN_BY_KODI:
            return None
        if handler is not None:
            handler(ctl, v, node, in_layout)
        if ctl.type in ir.GROUP_TYPES:
            cw, ch = w, h
            if ctl.type == "grouplist":
                # CGUIWindow::LoadControl sizes the children by the list's GetWidth/GetHeight
                # while it is still empty: CLAMP(0, m_minSize, size) along its orientation
                if p.get("horizontal"):
                    cw = min_w or 0.0
                else:
                    ch = min_h or 0.0
            ctl.children = self.children(node, cw, ch, in_layout, container_id,
                                         ctl.type == "grouplist")
            if not ctl.id and not in_layout and _has_focus_anims(anims):
                ids = _descendant_ids(ctl.children)
                if ids:
                    p["focusExpr"] = self._bool(" | ".join("Control.HasFocus(%d)" % i for i in ids))
        if ctl.in_layout:
            self._label_report_layout(ctl)
        return ctl

    def _anim_conds(self, a):
        if a.get("cond"):
            self._bool(a["cond"])
        if a.get("loadCond"):
            self._bool(a["loadCond"])

    def _label_report_layout(self, ctl):
        pass

    # --- shared readers --------------------------------------------------

    def label_info(self, v):
        li = {}
        font = v.child_text("font")
        if font is not None:
            li["font"] = self.font_name(font)
        for tag, key in (("textcolor", "textColor"), ("focusedcolor", "focusedColor"),
                         ("disabledcolor", "disabledColor"), ("shadowcolor", "shadowColor"),
                         ("selectedcolor", "selectedColor"), ("invalidcolor", "invalidColor")):
            c = get_color(v, tag)
            if c:
                li[key] = c
                if c.startswith("$"):
                    self._label(c)
        al = get_align(v)
        if al:
            li["align"] = al
        ay = get_aligny(v)
        if ay == "center":
            li["alignY"] = "center"
        for tag, key in (("textoffsetx", "offsetX"), ("textoffsety", "offsetY")):
            t = v.child_text(tag)
            if t is not None:
                li[key] = atof(t)
        t = v.child_text("textwidth")
        if t is not None:
            li["width"] = atof(t)
        t = v.child_text("angle")
        if t is not None:
            li["angle"] = -atoi(t)
        t = v.child_text("scrollspeed")
        if t is not None:
            li["scrollSpeed"] = atoi(t)
        t = get_string_label(v, "scrollsuffix")
        if t is not None:
            li["scrollSuffix"] = t
        return li

    def font_name(self, name):
        """GUIFontManager::GetFont: case-insensitive, unknown names fall back
        to font13, an empty name is no font (no text)."""
        if not name:
            return ""
        for f in self.skin.fonts:
            if f.lower() == name.lower():
                return f
        self._unsupported("unknown font " + name)
        return self.font_name("font13") if name.lower() != "font13" else ""

    def tex(self, v, tag):
        t = get_texture(v, tag)
        if t is None:
            return None
        self._tex_report(t)
        return t

    def _tex_report(self, t):
        if t.get("src") and "$" in t["src"]:
            self._label(t["src"])
        if t.get("diffuse", "").startswith("$"):
            self._label(t["diffuse"])

    def scroll_mode(self, v):
        n = v.first("scroll")
        if n is None or n.text is None:
            return None
        return "always" if get_bool(v, "scroll", False) else "never"

    def _labels(self, v, tag="label"):
        labels = get_info_labels(v, tag)
        for text, fb in labels:
            self._label(text)
        return labels

    def _button_common(self, ctl, v):
        p = ctl.props
        p["labelInfo"] = self.label_info(v)
        lbl = get_string_label(v, "label")
        if lbl:
            p["label"] = self._label(lbl)
        lbl2 = get_string_label(v, "label2")
        if lbl2:
            p["label2"] = self._label(lbl2)
        for tag, key in (("texturefocus", "textureFocus"), ("texturenofocus", "textureNoFocus")):
            t = self.tex(v, tag)
            if t:
                p[key] = t
        if get_bool(v, "wrapmultiline", False):
            p["wrap"] = True
        p["pulse"] = get_bool(v, "pulseonselect", True)

    # --- per control type ------------------------------------------------

    def t_group(self, ctl, v, node, in_layout):
        pass

    def t_grouplist(self, ctl, v, node, in_layout):
        p = ctl.props
        if (v.child_text("orientation") or "").lower() == "horizontal":
            p["horizontal"] = True
        gap = v.child_text("itemgap")
        p["itemGap"] = atof(gap) if gap is not None else 5.0
        al = get_align(v)
        if al and al != "left":
            p["align"] = al
        if get_bool(v, "usecontrolcoords", False):
            p["useControlCoords"] = True

    def t_image(self, ctl, v, node, in_layout):
        p = ctl.props
        t = get_info_texture(v, "texture")
        if t is not None:
            self._tex_report(t)
            p["texture"] = t
        a = get_aspect(v)
        if a:
            p["aspect"] = a
        ft = v.child_text("fadetime")
        if ft:
            p["fadeTime"] = atoi(ft)
        bt = self.tex(v, "bordertexture")
        bs = v.child_text("bordersize")
        if bt or bs:
            # CGUIBorderedImage: the image is inset by the border size
            if bt:
                p["borderTexture"] = bt
            if bs:
                b = rect4(bs)
                p["borderSize"] = b
                ctl.x += b[0]
                ctl.y += b[1]
                ctl.w -= b[0] + b[2]
                ctl.h -= b[1] + b[3]
        for tag in ("imagefilter", "diffusefilter"):
            if v.first(tag) is not None:
                self._unsupported("image " + tag)

    def t_multiimage(self, ctl, v, node, in_layout):
        p = ctl.props
        t = get_info_texture(v, "imagepath")
        if t is None:
            t = get_info_texture(v, "texture")
        if t is not None:
            self._tex_report(t)
            p["texture"] = t
        a = get_aspect(v)
        if a:
            p["aspect"] = a
        for tag, key in (("timeperimage", "timePerImage"), ("fadetime", "fadeTime"),
                         ("pauseatend", "pauseAtEnd")):
            t2 = v.child_text(tag)
            if t2:
                p[key] = atoi(t2)
        if get_bool(v, "randomize", False):
            p["randomize"] = True
        if not get_bool(v, "loop", True):
            p["loop"] = False

    def t_label(self, ctl, v, node, in_layout):
        p = ctl.props
        labels = self._labels(v)
        if labels:
            p["label"], fb = labels[0]
            if fb:
                p["fallback"] = fb
        p["labelInfo"] = self.label_info(v)
        if get_bool(v, "wrapmultiline", False):
            p["wrap"] = True
        s = self.scroll_mode(v)
        if s:
            p["scroll"] = s
        if get_bool(v, "haspath", False):
            p["hasPath"] = True
        if in_layout:
            p["listLabel"] = True

    def t_fadelabel(self, ctl, v, node, in_layout):
        p = ctl.props
        p["labels"] = [t for t, _ in self._labels(v)]
        p["labelInfo"] = self.label_info(v)
        s = self.scroll_mode(v)
        if s:
            p["scroll"] = s
        if not get_bool(v, "scrollout", True):
            p["scrollOut"] = False
        t = v.child_text("pauseatend")
        if t:
            p["pauseAtEnd"] = atoi(t)
        if get_bool(v, "randomize", False):
            p["randomize"] = True

    def t_textbox(self, ctl, v, node, in_layout):
        p = ctl.props
        labels = self._labels(v)
        if labels:
            p["label"], fb = labels[0]
            if fb:
                p["fallback"] = fb
        p["labelInfo"] = self.label_info(v)
        mono = v.child_text("monofont")
        if mono:
            p["monoFont"] = mono
        a = v.first("autoscroll")
        if a is not None:
            p["autoScroll"] = {"time": atoi(a.get("time")), "delay": atoi(a.get("delay")),
                               "repeat": atoi(a.get("repeat")),
                               "cond": self._bool(a.text or "")}

    def t_button(self, ctl, v, node, in_layout):
        self._button_common(ctl, v)

    def t_togglebutton(self, ctl, v, node, in_layout):
        self._button_common(ctl, v)
        p = ctl.props
        for tag, key in (("alttexturefocus", "altTextureFocus"),
                         ("alttexturenofocus", "altTextureNoFocus")):
            t = self.tex(v, tag)
            if t:
                p[key] = t
        alt = get_string_label(v, "altlabel")
        if alt:
            p["altLabel"] = self._label(alt)
        sel = v.child_text("selected")
        if sel is None:
            sel = v.child_text("usealttexture")
        if sel:
            p["selectedExpr"] = self._bool(sel)

    def t_radiobutton(self, ctl, v, node, in_layout):
        self._button_common(ctl, v)
        p = ctl.props
        on_f, on_nf = self.tex(v, "textureradioonfocus"), self.tex(v, "textureradioonnofocus")
        if on_f is None or on_nf is None:
            on_f = self.tex(v, "textureradioon") or self.tex(v, "textureradiofocus") or on_f
            on_nf = on_f
        off_f, off_nf = self.tex(v, "textureradioofffocus"), self.tex(v, "textureradiooffnofocus")
        if off_f is None or off_nf is None:
            off_f = self.tex(v, "textureradiooff") or self.tex(v, "textureradionofocus") or off_f
            off_nf = off_f
        for key, t in (("radioOnFocus", on_f), ("radioOnNoFocus", on_nf),
                       ("radioOffFocus", off_f), ("radioOffNoFocus", off_nf),
                       ("radioOnDisabled", self.tex(v, "textureradioondisabled")),
                       ("radioOffDisabled", self.tex(v, "textureradiooffdisabled"))):
            if t:
                p[key] = t
        p["radioRect"] = [atof(v.child_text(t)) for t in
                          ("radioposx", "radioposy", "radiowidth", "radioheight")]
        sel = v.child_text("selected")
        if sel:
            p["selectedExpr"] = self._bool(sel)

    def t_colorbutton(self, ctl, v, node, in_layout):
        self._button_common(ctl, v)
        p = ctl.props
        for tag, key in (("texturecolormask", "colorMask"),
                         ("texturecolordisabledmask", "colorDisabledMask")):
            t = self.tex(v, tag)
            if t:
                p[key] = t
        box = get_color(v, "colorbox")
        if box:
            p["colorBox"] = box
        p["colorRect"] = [atof(v.child_text(t)) for t in
                          ("colorposx", "colorposy", "colorwidth", "colorheight")]

    def _spin_textures(self, v, p):
        for tag, key in (("textureup", "textureUp"), ("texturedown", "textureDown"),
                         ("textureupfocus", "textureUpFocus"),
                         ("texturedownfocus", "textureDownFocus"),
                         ("textureupdisabled", "textureUpDisabled"),
                         ("texturedowndisabled", "textureDownDisabled")):
            t = self.tex(v, tag)
            if t:
                p[key] = t
        sw, sh = v.child_text("spinwidth"), v.child_text("spinheight")
        p["spinWidth"] = atof(sw) if sw is not None else 16.0
        p["spinHeight"] = atof(sh) if sh is not None else 16.0
        p["spinPosX"] = atof(v.child_text("spinposx"))
        p["spinPosY"] = atof(v.child_text("spinposy"))

    def t_spincontrol(self, ctl, v, node, in_layout):
        p = ctl.props
        p["labelInfo"] = self.label_info(v)
        self._spin_textures(v, p)

    def t_spincontrolex(self, ctl, v, node, in_layout):
        self._button_common(ctl, v)
        self._spin_textures(v, ctl.props)

    def _slider_textures(self, v, p):
        for tag, key in (("texturesliderbackground", "textureBackground"),
                         ("texturesliderbar", "textureBar"),
                         ("texturesliderbarfocus", "textureBarFocus"),
                         ("textureslidernib", "textureNib"),
                         ("textureslidernibfocus", "textureNibFocus"),
                         ("texturesliderbardisabled", "textureBarDisabled"),
                         ("textureslidernibdisabled", "textureNibDisabled")):
            t = self.tex(v, tag)
            if t:
                p[key] = t

    def t_slider(self, ctl, v, node, in_layout):
        p = ctl.props
        self._slider_textures(v, p)
        if (v.child_text("orientation") or "").lower() == "horizontal":
            p["horizontal"] = True
        info = v.child_text("info")
        if info:
            p["info"] = self._label("$INFO[%s]" % info)

    def t_sliderex(self, ctl, v, node, in_layout):
        self._button_common(ctl, v)
        p = ctl.props
        self._slider_textures(v, p)
        sw, sh = v.child_text("sliderwidth"), v.child_text("sliderheight")
        p["sliderWidth"] = atof(sw) if sw is not None else 150.0
        p["sliderHeight"] = atof(sh) if sh is not None else 16.0
        info = v.child_text("info")
        if info:
            p["info"] = self._label("$INFO[%s]" % info)

    def t_progress(self, ctl, v, node, in_layout):
        p = ctl.props
        for tag, key in (("texturebg", "textureBg"), ("lefttexture", "textureLeft"),
                         ("midtexture", "textureMid"), ("righttexture", "textureRight"),
                         ("overlaytexture", "textureOverlay")):
            t = self.tex(v, tag)
            if t:
                p[key] = t
        if get_bool(v, "reveal", False):
            p["reveal"] = True
        info = v.child_text("info")
        if info:
            p["info"] = self._label("$INFO[%s]" % info)
        info2 = v.child_text("info2")
        if info2:
            p["info2"] = self._label("$INFO[%s]" % info2)

    def t_ranges(self, ctl, v, node, in_layout):
        self.t_progress(ctl, v, node, in_layout)
        ctl.props.pop("reveal", None)
        ctl.props.pop("info2", None)

    def t_scrollbar(self, ctl, v, node, in_layout):
        p = ctl.props
        for tag, key in (("texturesliderbackground", "textureBackground"),
                         ("texturesliderbar", "textureBar"),
                         ("texturesliderbarfocus", "textureBarFocus"),
                         ("textureslidernib", "textureNib"),
                         ("textureslidernibfocus", "textureNibFocus")):
            t = self.tex(v, tag)
            if t:
                p[key] = t
        if (v.child_text("orientation") or "").lower() == "horizontal":
            p["horizontal"] = True
        if not get_bool(v, "showonepage", True):
            p["showOnePage"] = False

    def t_edit(self, ctl, v, node, in_layout):
        self._button_common(ctl, v)
        hint = get_info_labels(v, "hinttext")
        if hint:
            ctl.props["hint"] = self._label(hint[0][0])

    def t_mover(self, ctl, v, node, in_layout):
        p = ctl.props
        for tag, key in (("texturefocus", "textureFocus"), ("texturenofocus", "textureNoFocus")):
            t = self.tex(v, tag)
            if t:
                p[key] = t
        ctl.type = "button"

    t_resize = t_mover

    def t_rss(self, ctl, v, node, in_layout):
        ctl.props["labelInfo"] = self.label_info(v)
        self._unsupported("rss feed contents")

    def t_gamecontroller(self, ctl, v, node, in_layout):
        self.t_image(ctl, v, node, in_layout)
        ctl.type = "image"
        self._unsupported("gamecontroller drawn as its texture")

    def t_epggrid(self, ctl, v, node, in_layout):
        self._unsupported("epggrid")
        ctl.type = "unknown"
        ctl.props["unknownType"] = "epggrid"

    def t_gamecontrollerlist(self, ctl, v, node, in_layout):
        self._unsupported("gamecontrollerlist")
        ctl.type = "unknown"
        ctl.props["unknownType"] = "gamecontrollerlist"

    # --- containers ------------------------------------------------------

    def _container(self, ctl, v, node, in_layout):
        p = ctl.props
        p["kind"] = ctl.type
        if (v.child_text("orientation") or "").lower() == "horizontal":
            p["horizontal"] = True
        ox, oy = v.child_text("offsetx"), v.child_text("offsety")
        if ox or oy:
            p["renderOffset"] = [atof(ox), atof(oy)]
        cache = min(max(atoi(v.child_text("preloaditems")), 0), 2)
        if cache:
            p["cacheItems"] = cache
        if ctl.type in ("fixedlist", "wraplist"):
            p["focusPosition"] = atoi(v.child_text("focusposition"))
        if ctl.type == "fixedlist":
            mv = atoi(v.child_text("movement"))
            sm = v.child_text("startmovement")
            em = v.child_text("endmovement")
            p["startMovement"] = atoi(sm) if sm is not None else mv
            p["endMovement"] = atoi(em) if em is not None else mv
            ay = get_aligny(v)
            p["alignY"] = {"top": "top", "bottom": "bottom"}.get(ay, "center")
        a = v.first("autoscroll")
        if a is not None:
            self._bool(a.text or "")
        layouts = []
        for c, conds in ir.flatten_props(node):
            if c.tag not in ("itemlayout", "focusedlayout"):
                continue
            conds = tuple(x for x in conds if x)
            for x in conds:
                self._bool(x)
            lw = atof(c.get("width")) or ctl.w
            lh = atof(c.get("height")) or ctl.h
            lw = max(1.0, lw)
            lh = max(1.0, lh)
            cond = c.get("condition", "")
            if cond:
                self._bool(cond)
            controls = self.children(c, lw, lh, True, ctl.id, False)
            layouts.append(Layout(c.tag == "focusedlayout", lw, lh, cond, list(conds), controls,
                                  max(0, atoi(c.get("infoupdate")))))
        ctl.layouts = layouts
        if not ctl.id:
            self._unsupported("container without id (state unknown)")

    t_list = _container
    t_panel = _container
    t_fixedlist = _container
    t_wraplist = _container


def _has_focus_anims(anims):
    return any(a["type"] in ("focus", "unfocus") for a in anims)


def _descendant_ids(items):
    ids = []
    for it in items:
        if isinstance(it, Cond):
            ids.extend(_descendant_ids(it.items))
        else:
            if it.id:
                ids.append(it.id)
            ids.extend(_descendant_ids(it.children))
    seen = []
    for i in ids:
        if i not in seen:
            seen.append(i)
    return seen


def _signature(obj):
    """A hashable value equal for IR trees that emit the same QML."""
    if isinstance(obj, Cond):
        return ("cond", obj.condition, tuple(_signature(i) for i in obj.items))
    if isinstance(obj, Layout):
        return ("layout", obj.focused, obj.w, obj.h, obj.condition, tuple(obj.load_conditions),
                tuple(_signature(i) for i in obj.controls))
    return ("control", obj.type, obj.id, obj.x, obj.y, obj.w, obj.h,
            json.dumps(obj.props, sort_keys=True), tuple(_signature(i) for i in obj.children),
            tuple(_signature(i) for i in obj.layouts))


def _minimise(minterms, size):
    """Quine-McCluskey prime implicants and a greedy cover -> [(value, mask)], mask bits
    set where the variable matters. Bit (size-1-i) is variable i."""
    full = (1 << size) - 1
    current = {(m, full) for m in minterms}
    primes = set()
    while current:
        merged = set()
        used = set()
        lst = sorted(current)
        for i, (v1, m1) in enumerate(lst):
            for v2, m2 in lst[i + 1:]:
                if m1 != m2:
                    continue
                diff = (v1 ^ v2) & m1
                if diff and not diff & (diff - 1):
                    merged.add((v1 & ~diff, m1 & ~diff))
                    used.add((v1, m1))
                    used.add((v2, m2))
        primes |= current - used
        current = merged
    remaining = set(minterms)
    cover = []
    while remaining:
        best = max(sorted(primes), key=lambda p: sum(1 for m in remaining
                                                    if m & p[1] == p[0] & p[1]))
        cover.append(best)
        remaining = {m for m in remaining if m & best[1] != best[0] & best[1]}
    return cover


def _sum_of_products(terms, names):
    size = len(names)
    products = []
    for value, mask in terms:
        factors = []
        for i, name in enumerate(names):
            bit = 1 << (size - 1 - i)
            if mask & bit:
                factors.append(("[%s]" % name) if value & bit else ("![%s]" % name))
        if not factors:
            return ""
        products.append(" + ".join(factors))
    if len(products) == 1:
        return products[0]
    return " | ".join(("[%s]" % p) if " + " in p else p for p in products)
