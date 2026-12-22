# Copyright (C) 2026 Team Kodi
# This file is part of Kodi - https://kodi.tv
#
# SPDX-License-Identifier: GPL-2.0-or-later
# See LICENSES/README.md for more information.

"""Port of guilib/GUIIncludes.cpp.

One deliberate difference: Kodi evaluates `<include condition="...">` once,
when the window loads. A condition that is not a constant cannot be decided
here, so the include is expanded into a `<__cond condition="...">` element at
its place; the emitter turns that into content created only if the condition
holds when the window is created.
"""

import os

from . import xmltree

COND_TAG = "__cond"

CONSTANT_ATTRIBUTES = {
    "acceleration", "border", "center", "delay", "end", "h", "height", "max", "min",
    "repeat", "start", "time", "w", "width", "x", "y",
}

CONSTANT_NODES = {
    "bordersize", "bottom", "centerbottom", "centerleft", "centerright", "centertop",
    "depth", "fadetime", "focusposition", "height", "itemgap", "left", "movement",
    "offsetx", "offsety", "pauseatend", "posx", "posy", "radioheight", "radioposx",
    "radioposy", "radiowidth", "right", "sliderheight", "sliderwidth", "spinheight",
    "spinposx", "spinposy", "spinwidth", "textoffsetx", "textoffsety", "textwidth",
    "timeperimage", "top", "width",
}

EXPRESSION_ATTRIBUTE = "condition"

EXPRESSION_NODES = {"enable", "selected", "usealttexture", "visible"}

NO_PARAMS_FOUND, PARAMS_RESOLVED, SINGLE_UNDEFINED_PARAM_RESOLVED = range(3)


def find_end_bracket(s, opener, closer, start):
    blocks = 1
    for i in range(start, len(s)):
        c = s[i]
        if c == opener:
            blocks += 1
        elif c == closer:
            blocks -= 1
            if not blocks:
                return i
    return -1


def replace_keyword(s, keyword, func):
    """CGUIInfoLabel::ReplaceSpecialKeywordReferences: (replaced?, output)."""
    prefix = "$" + keyword + "["
    index = 0
    out = []
    while True:
        start = s.find(prefix, index)
        if start < 0:
            break
        value_pos = start + len(prefix)
        end = find_end_bracket(s, "[", "]", value_pos)
        if end < 0:
            break
        out.append(s[index:start])
        out.append(func(s[value_pos:end]))
        index = end + 1
    if index:
        out.append(s[index:])
        return True, "".join(out)
    return False, s


def static_condition(condition):
    """True/False for a condition Kodi treats as constant, else None."""
    c = condition.strip()
    if not c:
        return False  # Register("") gives no InfoPtr: the include is skipped
    low = c.lower()
    if low in ("true", "yes"):
        return True
    if low in ("false", "no"):
        return False
    return None


class Includes:
    def __init__(self, skin_path_func, log=None, load_condition=None):
        """skin_path_func(file) -> absolute path of a file in the skin's xml folder.
        load_condition(expr) -> True/False/None decides `<include file condition>`
        at skin load, None meaning unknown."""
        self.skin_path = skin_path_func
        self.load_condition = load_condition
        self.includes = {}      # name -> (definition Node, default params)
        self.defaults = {}      # control type -> Node
        self.constants = {}
        self.variables = {}     # name -> Node
        self.expressions = {}   # name -> "[...]"
        self.maps = {}          # name -> {key: value}
        self.map_refs = {}
        self.files = []
        self.log = log if log is not None else []

    # --- loading ---------------------------------------------------------

    def load(self, path):
        if not self._load_internal(path):
            return
        self._flatten_expressions()
        self._flatten_variable_conditions()

    def _load_internal(self, path):
        if path in self.files:
            return True
        if not os.path.exists(path):
            self.log.append("include file not found: %s" % path)
            return False
        try:
            root = xmltree.parse_file(path)
        except Exception as e:  # noqa: BLE001 - report and go on, as Kodi does
            self.log.append("error loading include file %s: %s" % (path, e))
            return False
        if root.tag.lower() != "includes":
            self.log.append("%s: root element <includes> required" % path)
            return False
        self._load_defaults(root)
        self._load_constants(root)
        self._load_expressions(root)
        self._load_variables(root)
        self._load_includes(root)
        self._load_maps(root)
        self.files.append(path)
        return True

    def _load_defaults(self, root):
        for child in root.all("default"):
            t = child.get("type")
            if t is not None and child.has_first_child():
                self.defaults.setdefault(t, child)

    def _load_expressions(self, root):
        for child in root.all("expression"):
            name = child.get("name")
            if name is not None and child.text is not None:
                self.expressions.setdefault(name, "[" + child.text + "]")

    def _load_constants(self, root):
        for child in root.all("constant"):
            name = child.get("name")
            if name is not None and child.text is not None:
                self.constants.setdefault(name, child.text)

    def _load_variables(self, root):
        for child in root.all("variable"):
            name = child.get("name")
            if name is not None and child.has_first_child():
                self.variables.setdefault(name, child)

    def _load_maps(self, root):
        for m in root.all("map"):
            name = m.get("name")
            if not name:
                continue
            self.maps.pop(name, None)
            self.map_refs.pop(name, None)
            if m.get("ref"):
                self.map_refs[name] = m.get("ref")
            entries = {}
            for e in m.all("entry"):
                key = e.get("key")
                if key and e.text is not None:
                    entries.setdefault(key, e.text)
            if entries:
                self.maps[name] = entries

    def _load_includes(self, root):
        for child in root.all("include"):
            name = child.get("name")
            if name is not None and child.has_first_child():
                definition = child.first("definition")
                body = definition if definition is not None else child
                params = {}
                have_params = self.get_parameters(child, "default", params)
                if have_params and definition is None:
                    self.log.append("invalid include definition: %s" % name)
                else:
                    self.includes.setdefault(name, (body, params))
            elif child.get("file") is not None:
                path = self.skin_path(child.get("file"))
                cond = child.get("condition")
                if cond is not None:
                    value = self.load_condition(cond) if self.load_condition else None
                    if value is None:
                        self.log.append("conditional include file loaded unconditionally: %s (%s)"
                                        % (child.get("file"), cond))
                    elif not value:
                        continue
                self._load_internal(path)

    def _flatten_expressions(self):
        for key in sorted(self.expressions):
            self.expressions[key] = self._flatten_expression(self.expressions[key], [key])

    def _flatten_expression(self, expression, resolved):
        original = expression

        def repl(name):
            if name in resolved:
                self.log.append('circular expression "%s": %s' % (resolved[-1], original))
                return ""
            if name not in self.expressions:
                return ""
            self.expressions[name] = self._flatten_expression(self.expressions[name],
                                                              resolved + [name])
            return self.expressions[name]

        return replace_keyword(expression, "EXP", repl)[1]

    def _flatten_variable_conditions(self):
        for var in self.variables.values():
            for value in var.all("value"):
                cond = value.get("condition")
                if cond is not None:
                    value.attrib["condition"] = self.resolve_expressions(cond)

    # --- resolving -------------------------------------------------------

    def resolve(self, node, include_conditions=None):
        """CGUIIncludes::Resolve. include_conditions collects runtime include conditions."""
        if node is None:
            return
        self._set_defaults(node)
        self._resolve_constants(node)
        self._resolve_expressions_node(node)
        self._resolve_includes(node, include_conditions)
        i = 0
        while i < len(node.children):
            self.resolve(node.children[i], include_conditions)
            i += 1

    def _set_defaults(self, node):
        if node.tag != "control":
            return
        default = self.defaults.get(node.get("type", ""))
        if default is None:
            return
        has_posx = node.first("posx") is not None
        has_posy = node.first("posy") is not None
        for tag in default.children:
            v = tag.tag
            if has_posx and v in ("left", "right", "centerleft", "centerright"):
                continue
            if has_posy and v in ("top", "bottom", "centertop", "centerbottom"):
                continue
            node.append(tag.clone())

    def resolve_constant(self, value):
        return ",".join(self.constants.get(v, v) for v in value.split(","))

    def _resolve_constants(self, node):
        if node.text is not None and node.tag in CONSTANT_NODES:
            node.text = self.resolve_constant(node.text)
        else:
            for k in list(node.attrib):
                if k in CONSTANT_ATTRIBUTES:
                    node.attrib[k] = self.resolve_constant(node.attrib[k])

    def resolve_expressions(self, expression):
        return replace_keyword(expression, "EXP", lambda n: self.expressions.get(n, ""))[1]

    def _resolve_expressions_node(self, node):
        if node.text is not None and node.tag in EXPRESSION_NODES:
            node.text = self.resolve_expressions(node.text)
        else:
            if EXPRESSION_ATTRIBUTE in node.attrib:
                node.attrib[EXPRESSION_ATTRIBUTE] = self.resolve_expressions(
                    node.attrib[EXPRESSION_ATTRIBUTE])

    def _resolve_includes(self, node, include_conditions):
        include = node.first("include")
        while include is not None:
            f = include.get("file")
            if f is not None:
                if f.startswith("resource://"):
                    self.log.append("resource include not supported: %s" % f)
                    include = _next_sibling(node, include, "include")
                    continue
                self.load(self.skin_path(f))

            target = node
            condition = include.get("condition")
            if condition is not None:
                condition = self.resolve_expressions(condition)
                value = static_condition(condition)
                if value is None:
                    if include_conditions is not None:
                        include_conditions.append(condition)
                    target = xmltree.Node(COND_TAG, {"condition": condition}, source=include.source)
                elif not value:
                    include = _next_sibling(node, include, "include")
                    continue

            params = {}
            name = include.get("content")
            if name is not None:
                tag_name = name
                self.get_parameters(include, "value", params)
            else:
                tag_name = include.text if include.text is not None else ""

            entry = self.includes.get(tag_name)
            if entry is None:
                self.log.append("invalid include: %s" % tag_name)
                include = _next_sibling(node, include, "include")
                continue

            definition, default_params = entry
            for k, v in default_params.items():
                params.setdefault(k, v)

            if target is not node:
                node.insert_before(include, target)
            for def_child in list(definition.children):
                inserted = def_child.clone()
                if target is node:
                    node.insert_before(include, inserted)
                else:
                    target.append(inserted)
                self._insert_nested(target, include, inserted)
                self.resolve_parameters_for_node(inserted, params)

            node.remove(include)
            include = node.first("include")

    @staticmethod
    def _insert_nested(controls, include, node):
        if node.tag == "nested":
            nested = node
            target = controls
        else:
            nested = node.first("nested")
            target = node
        if nested is None:
            return
        for child in include.children:
            if child.tag != "param":
                target.insert_before(nested, child.clone())
        if nested is not node:
            target.remove(nested)

    @staticmethod
    def get_parameters(include, value_attribute, params):
        found = False
        if include is not None:
            plist = include.all("param")
            found = bool(plist)
            for param in plist:
                pname = param.get("name", "")
                if not pname:
                    continue
                value = param.get(value_attribute)
                if value is None:
                    value = param.text if param.text is not None else ""
                params.setdefault(pname, value)
        return found

    @staticmethod
    def resolve_parameters(text, params):
        stats = {"total": 0, "undefined": 0}

        def repl(name):
            stats["total"] += 1
            if name in params:
                return params[name]
            stats["undefined"] += 1
            return ""

        replaced, out = replace_keyword(text, "PARAM", repl)
        if not replaced:
            return NO_PARAMS_FOUND, text
        if stats["undefined"] == 1 and stats["total"] == 1 and out == "":
            return SINGLE_UNDEFINED_PARAM_RESOLVED, out
        return PARAMS_RESOLVED, out

    def resolve_parameters_for_node(self, node, params):
        if node is None:
            return
        for k in list(node.attrib):
            result, value = self.resolve_parameters(node.attrib[k], params)
            if (result == SINGLE_UNDEFINED_PARAM_RESOLVED and node.tag == "param" and k == "value"
                    and node.parent is not None and node.parent.tag == "include"):
                node.parent.remove(node)
                return
            elif result != NO_PARAMS_FOUND:
                node.attrib[k] = value
        if node.text is not None:
            result, value = self.resolve_parameters(node.text, params)
            if (result == SINGLE_UNDEFINED_PARAM_RESOLVED and node.tag == "param"
                    and node.parent is not None and node.parent.tag == "include"):
                node.parent.remove(node)
            elif result != NO_PARAMS_FOUND:
                node.text = value
        else:
            for child in list(node.children):
                self.resolve_parameters_for_node(child, params)


def _next_sibling(parent, node, tag):
    idx = parent.index_of(node)
    for c in parent.children[idx + 1:]:
        if c.tag == tag:
            return c
    return None
