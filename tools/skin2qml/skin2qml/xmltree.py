# Copyright (C) 2026 Team Kodi
# This file is part of Kodi - https://kodi.tv
#
# SPDX-License-Identifier: GPL-2.0-or-later
# See LICENSES/README.md for more information.

"""A small mutable XML tree with the TinyXML behaviour guilib relies on.

Kodi parses skins with TinyXML, white space not condensed: an element's first
child is a text node only if the text before its first child element is not
blank, and that text keeps its white space. Comments are dropped here; guilib
never reads them.
"""

import xml.etree.ElementTree as ET


class Node:
    __slots__ = ("tag", "attrib", "text", "children", "parent", "source")

    def __init__(self, tag, attrib=None, text=None, source=None):
        self.tag = tag
        self.attrib = dict(attrib) if attrib else {}
        self.text = text
        self.children = []
        self.parent = None
        self.source = source

    # --- tree access -----------------------------------------------------

    def get(self, name, default=None):
        return self.attrib.get(name, default)

    def first(self, tag):
        for child in self.children:
            if child.tag == tag:
                return child
        return None

    def all(self, tag):
        return [c for c in self.children if c.tag == tag]

    def first_text(self):
        """FirstChild()->Value() when the first child is a text node, else None."""
        return self.text

    def child_text(self, tag):
        """XMLUtils::GetString: None if no such element, '' if it is empty."""
        node = self.first(tag)
        if node is None:
            return None
        if node.text is not None:
            return node.text
        if node.children:
            return node.children[0].tag  # TinyXML: Value() of an element is its name
        return ""

    def has_first_child(self):
        return self.text is not None or bool(self.children)

    # --- mutation --------------------------------------------------------

    def clone(self):
        n = Node(self.tag, self.attrib, self.text, self.source)
        for c in self.children:
            cc = c.clone()
            cc.parent = n
            n.children.append(cc)
        return n

    def append(self, node):
        node.parent = self
        self.children.append(node)
        return node

    def insert_before(self, ref, node):
        idx = self.children.index(ref)
        node.parent = self
        self.children.insert(idx, node)
        return node

    def remove(self, node):
        for i, c in enumerate(self.children):
            if c is node:
                del self.children[i]
                node.parent = None
                return

    def index_of(self, node):
        for i, c in enumerate(self.children):
            if c is node:
                return i
        return -1

    # --- debugging -------------------------------------------------------

    def to_xml(self, indent=0):
        pad = "  " * indent
        attrs = "".join(' %s="%s"' % (k, _esc(v)) for k, v in self.attrib.items())
        if not self.children and self.text is None:
            return "%s<%s%s/>" % (pad, self.tag, attrs)
        if not self.children:
            return "%s<%s%s>%s</%s>" % (pad, self.tag, attrs, _esc(self.text), self.tag)
        inner = "\n".join(c.to_xml(indent + 1) for c in self.children)
        text = _esc(self.text) if self.text is not None else ""
        return "%s<%s%s>%s\n%s\n%s</%s>" % (pad, self.tag, attrs, text, inner, pad, self.tag)

    def __repr__(self):
        return "<Node %s %r>" % (self.tag, self.attrib)


def _esc(s):
    return s.replace("&", "&amp;").replace("<", "&lt;").replace(">", "&gt;").replace('"', "&quot;")


def _convert(el, source):
    text = el.text
    if text is not None and text.strip() == "":
        text = None
    node = Node(el.tag, el.attrib, text, source)
    for child in el:
        if not isinstance(child.tag, str):
            continue  # comments, processing instructions
        node.append(_convert(child, source))
    return node


def parse_file(path):
    tree = ET.parse(path)
    return _convert(tree.getroot(), path)


def parse_string(text, source="<string>"):
    return _convert(ET.fromstring(text), source)
