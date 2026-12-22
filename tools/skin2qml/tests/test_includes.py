# Copyright (C) 2026 Team Kodi
# This file is part of Kodi - https://kodi.tv
#
# SPDX-License-Identifier: GPL-2.0-or-later
# See LICENSES/README.md for more information.

import os
import sys
import unittest

sys.path.insert(0, os.path.join(os.path.dirname(__file__), ".."))

from skin2qml import xmltree  # noqa: E402
from skin2qml.includes import Includes, replace_keyword  # noqa: E402

INCLUDES = """
<includes>
  <constant name="gap">10</constant>
  <constant name="w">300</constant>
  <expression name="a">Player.HasVideo</expression>
  <expression name="b">$EXP[a] + !Skin.HasSetting(x)</expression>
  <default type="label">
    <font>font13</font>
    <left>5</left>
    <top>6</top>
  </default>
  <include name="Plain">
    <control type="image"><texture>plain.png</texture></control>
  </include>
  <include name="WithParams">
    <param name="x" default="1"/>
    <param name="label">default label</param>
    <definition>
      <control type="label" id="$PARAM[id]">
        <left>$PARAM[x]</left>
        <label>$PARAM[label]</label>
        <visible>$PARAM[vis]</visible>
      </control>
    </definition>
  </include>
  <include name="Outer">
    <definition>
      <include content="WithParams">
        <param name="x" value="$PARAM[ox]"/>
        <param name="label" value="outer $PARAM[name]"/>
      </include>
    </definition>
  </include>
  <include name="Wrapper">
    <control type="group">
      <nested/>
      <control type="image"/>
    </control>
  </include>
  <include name="TopNested">
    <control type="image"><texture>before.png</texture></control>
    <nested/>
  </include>
  <include name="Anim">
    <animation effect="fade" time="200">WindowOpen</animation>
  </include>
</includes>
"""


def make(window_xml):
    inc = Includes(lambda f: f)
    root = xmltree.parse_string(INCLUDES)
    inc._load_defaults(root)
    inc._load_constants(root)
    inc._load_expressions(root)
    inc._load_variables(root)
    inc._load_includes(root)
    inc._flatten_expressions()
    win = xmltree.parse_string(window_xml)
    conds = []
    inc.resolve(win, conds)
    return win, conds, inc


class ReplaceKeywordTest(unittest.TestCase):
    def test_nested_brackets(self):
        ok, out = replace_keyword("a $PARAM[x[1]] b", "PARAM", lambda n: "<%s>" % n)
        self.assertTrue(ok)
        self.assertEqual(out, "a <x[1]> b")

    def test_missing_bracket_leaves_input(self):
        ok, out = replace_keyword("a $PARAM[x", "PARAM", lambda n: "?")
        self.assertFalse(ok)
        self.assertEqual(out, "a $PARAM[x")


class IncludesTest(unittest.TestCase):
    def test_plain_include(self):
        win, _, _ = make("<window><controls><include>Plain</include></controls></window>")
        controls = win.first("controls")
        self.assertEqual([c.tag for c in controls.children], ["control"])
        self.assertEqual(controls.children[0].first("texture").text, "plain.png")

    def test_params_and_defaults(self):
        win, _, _ = make("""<window><controls>
            <include content="WithParams"><param name="id" value="7"/></include>
          </controls></window>""")
        c = win.first("controls").children[0]
        self.assertEqual(c.get("id"), "7")
        self.assertEqual(c.first("left").text, "1")
        self.assertEqual(c.first("label").text, "default label")
        # undefined parameter resolves to empty
        self.assertEqual(c.first("visible").text, "")
        # <default type="label"> appended at the end, after the control's own tags
        self.assertEqual(c.children[-3].tag, "font")

    def test_undefined_param_forwarding_keeps_default(self):
        win, _, _ = make("""<window><controls>
            <include content="Outer"><param name="name" value="N"/></include>
          </controls></window>""")
        c = win.first("controls").children[0]
        # $PARAM[ox] was undefined: the <param name="x"> is dropped and the default 1 applies
        self.assertEqual(c.first("left").text, "1")
        self.assertEqual(c.first("label").text, "outer N")

    def test_nested(self):
        win, _, _ = make("""<window><controls>
            <include content="Wrapper"><control type="label"/></include>
          </controls></window>""")
        group = win.first("controls").children[0]
        self.assertEqual([c.get("type") for c in group.children], ["label", "image"])

    def test_top_level_nested(self):
        win, _, _ = make("""<window><controls>
            <include content="TopNested"><control type="label"/></include>
          </controls></window>""")
        tags = [(c.tag, c.get("type")) for c in win.first("controls").children]
        self.assertEqual(tags, [("control", "image"), ("control", "label"), ("nested", None)])

    def test_constants(self):
        win, _, _ = make("""<window><controls><control type="image">
            <width>w</width><left>gap</left>
            <animation effect="slide" end="gap,w" time="w">Focus</animation>
          </control></controls></window>""")
        c = win.first("controls").children[0]
        self.assertEqual(c.first("width").text, "300")
        self.assertEqual(c.first("left").text, "10")
        anim = c.first("animation")
        self.assertEqual(anim.get("end"), "10,300")
        self.assertEqual(anim.get("time"), "300")

    def test_expressions(self):
        win, _, _ = make("""<window><controls><control type="image">
            <visible>$EXP[b]</visible>
            <animation effect="fade" condition="$EXP[a]">Conditional</animation>
          </control></controls></window>""")
        c = win.first("controls").children[0]
        self.assertEqual(c.first("visible").text, "[[Player.HasVideo] + !Skin.HasSetting(x)]")
        self.assertEqual(c.first("animation").get("condition"), "[Player.HasVideo]")

    def test_default_skips_left_when_posx(self):
        win, _, _ = make("""<window><controls><control type="label">
            <posx>3</posx></control></controls></window>""")
        c = win.first("controls").children[0]
        self.assertIsNone(c.first("left"))
        self.assertEqual(c.first("top").text, "6")

    def test_static_conditions(self):
        win, conds, _ = make("""<window><controls>
            <include condition="true">Plain</include>
            <include condition="false">Plain</include>
            <include condition="">Plain</include>
          </controls></window>""")
        tags = [c.tag for c in win.first("controls").children]
        self.assertEqual(tags, ["control", "include", "include"])
        self.assertEqual(conds, [])

    def test_runtime_condition_wraps(self):
        win, conds, _ = make("""<window><controls>
            <include condition="$EXP[a]">Plain</include>
            <control type="label"/>
          </controls></window>""")
        children = win.first("controls").children
        self.assertEqual(children[0].tag, "__cond")
        self.assertEqual(children[0].get("condition"), "[Player.HasVideo]")
        self.assertEqual(children[0].children[0].first("texture").text, "plain.png")
        self.assertEqual(children[1].tag, "control")
        self.assertEqual(conds, ["[Player.HasVideo]"])

    def test_runtime_condition_on_property_include(self):
        win, _, _ = make("""<window><controls><control type="image">
            <include condition="Skin.HasSetting(x)">Anim</include>
          </control></controls></window>""")
        c = win.first("controls").children[0]
        self.assertEqual(c.children[0].tag, "__cond")
        self.assertEqual(c.children[0].children[0].tag, "animation")


if __name__ == "__main__":
    unittest.main()
