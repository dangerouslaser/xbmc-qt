.pragma library

/*
 *  Copyright (C) 2026 Team Kodi
 *  This file is part of Kodi - https://kodi.tv
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *  See LICENSES/README.md for more information.
 */

// Tweeners of guilib/Tween.h. t, duration in ms; result in [start, start + change].
function tween(name, easing, accel, t, start, change, duration) {
    if (duration <= 0)
        return start + change;
    var e = easing || "out";
    switch (name) {
    case "quadratic": {
        var a = accel ? accel : 1.0;
        if (e === "in") { t /= duration; return change * t * (a * t + 1 - a) + start; }
        if (e === "out") { t /= duration; return -change * t * (a * t - 1 - a) + start; }
        t /= duration / 2;
        if (t < 1)
            return change * t * (a * t + 1 - a) + start;
        t--;
        return -change * t * (a * t - 1 - a) + start;
    }
    case "cubic":
        if (e === "in") { t /= duration; return change * t * t * t + start; }
        if (e === "out") { t /= duration; t--; return change * (t * t * t + 1) + start; }
        t /= duration / 2;
        if (t < 1)
            return change / 2 * t * t * t + start;
        t -= 2;
        return change / 2 * (t * t * t + 2) + start;
    case "circle":
        if (e === "in") { t /= duration; return -change * (Math.sqrt(1 - t * t) - 1) + start; }
        if (e === "out") { t /= duration; t--; return change * Math.sqrt(1 - t * t) + start; }
        t /= duration / 2;
        if (t < 1)
            return -change / 2 * (Math.sqrt(1 - t * t) - 1) + start;
        t -= 2;
        return change / 2 * (Math.sqrt(1 - t * t) + 1) + start;
    case "back": {
        var s = 1.70158;
        if (e === "in") { t /= duration; return change * t * t * ((s + 1) * t - s) + start; }
        if (e === "out") { t /= duration; t--; return change * (t * t * ((s + 1) * t + s) + 1) + start; }
        t /= duration / 2;
        s *= 1.525;
        if (t < 1)
            return change / 2 * (t * t * ((s + 1) * t - s)) + start;
        t -= 2;
        return change / 2 * (t * t * ((s + 1) * t + s) + 2) + start;
    }
    case "sine":
        t /= duration;
        if (e === "in") return change * (1 - Math.cos(t * Math.PI / 2)) + start;
        if (e === "out") return change * Math.sin(t * Math.PI / 2) + start;
        return change / 2 * (1 - Math.cos(Math.PI * t)) + start;
    case "bounce":
        if (e === "in") return change - bounceOut(duration - t, 0, change, duration) + start;
        if (e === "out") return bounceOut(t, start, change, duration);
        if (t < duration / 2)
            return (change - bounceOut(duration - t * 2, 0, change, duration) + start) * 0.5 + start;
        return bounceOut(t * 2 - duration, 0, change, duration) * 0.5 + change * 0.5 + start;
    case "elastic":
        return elastic(e, t, start, change, duration);
    default:
        return change * t / duration + start;
    }
}

function bounceOut(t, start, change, duration) {
    t /= duration;
    if (t < 1 / 2.75)
        return change * (7.5625 * t * t) + start;
    if (t < 2 / 2.75) { t -= 1.5 / 2.75; return change * (7.5625 * t * t + 0.75) + start; }
    if (t < 2.5 / 2.75) { t -= 2.25 / 2.75; return change * (7.5625 * t * t + 0.9375) + start; }
    t -= 2.625 / 2.75;
    return change * (7.5625 * t * t + 0.984375) + start;
}

function elastic(e, t, b, c, d) {
    if (t === 0)
        return b;
    var p = d * 0.3, s = p / 4;
    if (e === "in") {
        t /= d;
        if (t === 1) return b + c;
        t -= 1;
        return -(c * Math.pow(2, 10 * t) * Math.sin((t * d - s) * 2 * Math.PI / p)) + b;
    }
    if (e === "out") {
        t /= d;
        if (t === 1) return b + c;
        return c * Math.pow(2, -10 * t) * Math.sin((t * d - s) * 2 * Math.PI / p) + c + b;
    }
    t /= d / 2;
    if (t === 2) return b + c;
    p = d * 0.3 * 1.5; s = p / 4;
    if (t < 1) {
        t -= 1;
        return -0.5 * (c * Math.pow(2, 10 * t) * Math.sin((t * d - s) * 2 * Math.PI / p)) + b;
    }
    t -= 1;
    return c * Math.pow(2, -10 * t) * Math.sin((t * d - s) * 2 * Math.PI / p) * 0.5 + c + b;
}

// 2D affine transforms [a, b, c, d, tx, ty]: x' = a x + b y + tx, y' = c x + d y + ty.
function identity() { return [1, 0, 0, 1, 0, 0]; }

function mul(m, n) { // m * n: n applied first
    return [m[0] * n[0] + m[1] * n[2], m[0] * n[1] + m[1] * n[3],
            m[2] * n[0] + m[3] * n[2], m[2] * n[1] + m[3] * n[3],
            m[0] * n[4] + m[1] * n[5] + m[4], m[2] * n[4] + m[3] * n[5] + m[5]];
}

function translate(x, y) { return [1, 0, 0, 1, x, y]; }

function scaleAbout(sx, sy, cx, cy) { return [sx, 0, 0, sy, cx - sx * cx, cy - sy * cy]; }

function rotateAbout(rad, cx, cy) {
    var c = Math.cos(rad), s = Math.sin(rad);
    return [c, -s, s, c, -cx * c + s * cy + cx, -cx * s - c * cy + cy];
}

function isIdentity(m) {
    return m[0] === 1 && m[1] === 0 && m[2] === 0 && m[3] === 1 && m[4] === 0 && m[5] === 0;
}

function toMatrix4x4(m) {
    return Qt.matrix4x4(m[0], m[1], 0, m[4],
                        m[2], m[3], 0, m[5],
                        0, 0, 1, 0,
                        0, 0, 0, 1);
}

// Colours: "" none, "AARRGGBB"/"RRGGBB" literal, a skin colour name, or an info label whose
// value is one of these.
function isInfo(spec) {
    return typeof spec === "string" && spec.length > 0 && spec.charAt(0) === "$";
}

function parseHex(s) {
    var m = /^\s*(?:0x)?([0-9a-fA-F]+)/.exec(s);
    if (!m)
        return null;
    var h = m[1];
    if (h.length > 8)
        h = h.substr(h.length - 8);
    while (h.length < 8)
        h = "0" + h;
    return h;
}

// A Kodi colour value (name or hex) -> QML color.
function color(kodi, value) {
    if (value === undefined || value === null || value === "")
        return "transparent";
    if (typeof value !== "string")
        return value;
    return kodi.color(value.replace(/^[= ]+/, ""));
}

function isZero(c) {
    return c.a === 0 && c.r === 0 && c.g === 0 && c.b === 0;
}

function multiply(c1, c2) {
    return Qt.rgba(c1.r * c2.r, c1.g * c2.g, c1.b * c2.b, c1.a * c2.a);
}

// Kodi label markup -> {text, rich}. rich means Text.StyledText.
function escapeHtml(s) {
    return s.replace(/&/g, "&amp;").replace(/</g, "&lt;").replace(/>/g, "&gt;");
}

function capitalize(s) {
    return s.replace(/(^|\s)(\S)/g, function (m, a, b) { return a + b.toUpperCase(); });
}

function hexColor(c) {
    function h(v) { var s = Math.round(v * 255).toString(16); return s.length < 2 ? "0" + s : s; }
    return "#" + h(c.a) + h(c.r) + h(c.g) + h(c.b);
}

function markup(kodi, text, fontStyle) {
    if (text === undefined || text === null)
        text = "";
    var upper = fontStyle && fontStyle.indexOf("uppercase") >= 0;
    var lower = fontStyle && fontStyle.indexOf("lowercase") >= 0;
    var capital = fontStyle && fontStyle.indexOf("capitalize") >= 0;
    if (text.indexOf("[") < 0) {
        if (upper) text = text.toUpperCase();
        if (lower) text = text.toLowerCase();
        if (capital) text = capitalize(text);
        if (text.indexOf("\n") < 0)
            return { text: text, rich: false };
        return { text: escapeHtml(text).replace(/\n/g, "<br>"), rich: true };
    }
    var out = "";
    var depth = { B: 0, I: 0, LIGHT: 0, UPPERCASE: 0, LOWERCASE: 0, CAPITALIZE: 0 };
    var colors = [];
    var style = { B: 0, I: 0, UPPERCASE: upper ? 1 : 0, LOWERCASE: lower ? 1 : 0, CAPITALIZE: capital ? 1 : 0 };
    var startPos = 0;
    var any = false;

    function emit(seg) {
        if (style.UPPERCASE) seg = seg.toUpperCase();
        if (style.LOWERCASE) seg = seg.toLowerCase();
        if (style.CAPITALIZE) seg = capitalize(seg);
        seg = escapeHtml(seg).replace(/\n/g, "<br>").replace(/\t/g, "&nbsp;&nbsp;&nbsp;&nbsp;");
        if (!seg.length)
            return;
        if (style.B) seg = "<b>" + seg + "</b>";
        if (style.I) seg = "<i>" + seg + "</i>";
        if (colors.length)
            seg = "<font color=\"" + colors[colors.length - 1] + "\">" + seg + "</font>";
        out += seg;
    }

    var pos = text.indexOf("[");
    while (pos >= 0 && pos + 1 < text.length) {
        var endPos = pos++;
        var on = true;
        if (text.charAt(pos) === "/") { on = false; pos++; }
        var tag = null, newLine = false, colorChange = false, newColor = null, tabs = 0;
        var names = ["B", "I", "UPPERCASE", "LOWERCASE", "CAPITALIZE", "LIGHT"];
        for (var i = 0; i < names.length; i++) {
            var n = names[i];
            if (text.substr(pos, n.length + 1) === n + "]") {
                pos += n.length + 1;
                if (on) {
                    if (text.indexOf("[/" + n + "]", pos) >= 0)
                        depth[n]++;
                } else if (depth[n] > 0) {
                    depth[n]--;
                }
                tag = n;
                break;
            }
        }
        if (!tag) {
            if (text.substr(pos, 5) === "TABS]") {
                pos += 5;
                if (on) {
                    var end = text.indexOf("[/TABS]", pos);
                    if (end >= 0) {
                        tabs = parseInt(text.substring(pos, end)) || 0;
                        pos = end + 7;
                    }
                }
                if (!tabs)
                    tabs = -1;
            } else if (text.substr(pos, 3) === "CR]" && on) {
                newLine = true;
                pos += 3;
            } else if (text.substr(pos, 5) === "COLOR") {
                var finish = text.indexOf("]", pos + 5);
                if (on && finish >= 0 && text.indexOf("[/COLOR]", finish) >= 0) {
                    var cname = text.substring(pos + 5, finish).trim();
                    newColor = hexColor(color(kodi, cname));
                    colorChange = "push";
                } else if (!on && finish === pos + 5 && colors.length > 0) {
                    colorChange = "pop";
                }
                if (finish >= 0)
                    pos = finish + 1;
            }
        }
        if (tag || colorChange || newLine || tabs) {
            emit(text.substring(startPos, endPos));
            if (newLine)
                out += "<br>";
            for (var t = 0; t < tabs; t++)
                out += "&nbsp;&nbsp;&nbsp;&nbsp;";
            any = true;
            startPos = pos;
            if (colorChange === "push")
                colors.push(newColor);
            else if (colorChange === "pop")
                colors.pop();
            style.B = depth.B > 0;
            style.I = depth.I > 0;
            style.UPPERCASE = upper || depth.UPPERCASE > 0;
            style.LOWERCASE = lower || depth.LOWERCASE > 0;
            style.CAPITALIZE = capital || depth.CAPITALIZE > 0;
        }
        pos = text.indexOf("[", pos);
    }
    emit(text.substring(startPos));
    if (!any && out.indexOf("<") < 0 && out.indexOf("&") < 0)
        return { text: out, rich: false };
    return { text: out, rich: true };
}

function aspectOf(name) {
    switch (name) {
    case "scale": return 1;
    case "keep": return 2;
    case "center": return 3;
    default: return 0;
    }
}

function alignOf(a) {
    if (a === "right") return Text.AlignRight;
    if (a === "center") return Text.AlignHCenter;
    if (a === "justify") return Text.AlignJustify;
    return Text.AlignLeft;
}
