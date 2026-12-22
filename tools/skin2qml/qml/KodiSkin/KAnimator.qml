/*
 *  Copyright (C) 2026 Team Kodi
 *  This file is part of Kodi - https://kodi.tv
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *  See LICENSES/README.md for more information.
 */

import QtQuick
import Kodi
import "KUtil.js" as U

// The animations of one control: guilib's CAnimation and the animation part of
// CGUIControl (QueueAnimation, CheckAnimation, UpdateStates, Animate). Drives the
// target's visibility, opacity and transform. Ticks only while an animation runs.
QtObject {
    id: an

    property Item target
    property var defs: []
    property bool skinVisible: true
    property bool focused: false
    property bool windowOpen: false
    // where guilib places the control in the frame its animations work in
    property real kodiX: 0
    property real kodiY: 0
    property int containerId: 0
    property int itemIndex: -1

    readonly property bool shown: visibleState === 2
    property int visibleState: 2 // 0 hidden, 1 delayed, 2 visible
    property real alpha: 1

    readonly property Matrix4x4 transform: Matrix4x4 {}

    property var anims: []
    property bool active: false
    property bool started: false
    property var conds: []

    readonly property int tUnfocus: -3
    readonly property int tHidden: -2
    readonly property int tWindowClose: -1
    readonly property int tWindowOpen: 1
    readonly property int tVisible: 2
    readonly property int tFocus: 3
    readonly property int tConditional: 4

    property Component boolComponent: Component { InfoBool {} }

    function typeOf(name) {
        switch (name) {
        case "unfocus": return tUnfocus;
        case "hidden": return tHidden;
        case "windowclose": return tWindowClose;
        case "windowopen": return tWindowOpen;
        case "visible": return tVisible;
        case "focus": return tFocus;
        default: return tConditional;
        }
    }

    function makeBool(expr) {
        var b = boolComponent.createObject(an, { expression: expr, containerId: an.containerId });
        b.itemIndex = Qt.binding(function () { return an.itemIndex; });
        return b;
    }

    function setup() {
        var list = [];
        for (var i = 0; i < defs.length; i++) {
            var d = defs[i];
            if (d.loadCond) {
                var once = boolComponent.createObject(an, { expression: d.loadCond });
                var keep = once.value;
                once.destroy();
                if (!keep)
                    continue;
            }
            var a = {
                type: typeOf(d.type), reversible: d.reversible !== false,
                repeat: d.repeat === "pulse" ? 1 : (d.repeat === "loop" ? 2 : 0),
                cond: null, lastCondition: false,
                queued: 0, process: 0, state: 0, start: 0, amount: 0,
                effects: [], delay: 0, length: 0
            };
            var minDelay = -1, total = 0;
            for (var j = 0; j < d.effects.length; j++) {
                var e = d.effects[j];
                a.effects.push({ def: e, m: U.identity(), a: 1 });
                if (minDelay < 0 || e.delay < minDelay)
                    minDelay = e.delay;
                total = Math.max(total, e.delay + e.time);
            }
            a.delay = minDelay < 0 ? 0 : minDelay;
            a.length = total - a.delay;
            if (d.cond) {
                a.cond = makeBool(d.cond);
                a.cond.valueChanged.connect(an.conditionsChanged);
            }
            list.push(a);
        }
        anims = list;
    }

    // --- CAnimation ------------------------------------------------------

    function resetAnim(a) { a.queued = 0; a.process = 0; a.state = 0; }

    function applyAnim(a) {
        a.queued = 0;
        if (a.repeat === 1) { a.amount = a.length; a.process = 2; a.state = 2; }
        else if (a.repeat === 2) { a.amount = 0; a.process = 1; a.state = 2; }
        else { a.process = 1; a.state = 3; a.amount = a.length; }
        calculate(a);
    }

    function step(a, time) {
        if (a.queued === 1) {
            a.start = a.process === 2 ? time - a.amount : time;
            a.process = 1;
        } else if (a.queued === 2) {
            if (a.process === 1)
                a.start = time - (a.length - a.amount);
            else if (a.process === 0)
                a.start = time;
            a.process = 2;
        }
        a.queued = 0;
        var cond = a.lastCondition;
        if (a.process === 1) {
            if (time - a.start < a.delay) {
                a.amount = 0; a.state = 1;
            } else if (time - a.start < a.length + a.delay) {
                a.amount = time - a.start - a.delay; a.state = 2;
            } else {
                a.amount = a.length;
                if (a.repeat === 1 && cond) { a.process = 2; a.start = time; }
                else if (a.repeat === 2 && cond) { a.amount = 0; a.start = time; }
                else a.state = 3;
            }
        } else if (a.process === 2) {
            if (time - a.start < a.length) {
                a.amount = a.length - (time - a.start); a.state = 2;
            } else {
                a.amount = 0;
                if (a.repeat === 1 && cond) { a.process = 1; a.start = time; }
                else a.state = 3;
            }
        }
    }

    function calculate(a) {
        for (var i = 0; i < a.effects.length; i++) {
            var ef = a.effects[i], e = ef.def;
            var offset;
            if (e.delay + e.time) {
                var t = a.delay + a.amount;
                offset = 0;
                if (t >= e.delay && t < e.delay + e.time)
                    offset = (t - e.delay) / e.time;
                else if (t >= e.delay + e.time)
                    offset = 1;
                offset = U.tween(e.tween || "linear", e.easing, e.accel, offset, 0, 1, 1);
            } else {
                offset = a.process === 1 ? 1 : 0;
            }
            applyEffect(ef, offset);
        }
    }

    function centerOf(e) {
        if (e.center === "auto")
            return [kodiX + target.width / 2, kodiY + target.height / 2];
        return e.center;
    }

    function applyEffect(ef, f) {
        var e = ef.def;
        ef.a = 1;
        switch (e.e) {
        case "fade":
            ef.m = U.identity();
            ef.a = ((e.end - e.start) * f + e.start) / 100;
            break;
        case "fadediffuse":
            ef.m = U.identity();
            break;
        case "slide":
            ef.m = U.translate((e.end[0] - e.start[0]) * f + e.start[0],
                               (e.end[1] - e.start[1]) * f + e.start[1]);
            break;
        case "zoom": {
            var c = centerOf(e);
            ef.m = U.scaleAbout(((e.end[0] - e.start[0]) * f + e.start[0]) / 100,
                                ((e.end[1] - e.start[1]) * f + e.start[1]) / 100, c[0], c[1]);
            break;
        }
        case "rotate": {
            var rc = centerOf(e);
            ef.m = U.rotateAbout(((e.end - e.start) * f + e.start) * Math.PI / 180, rc[0], rc[1]);
            break;
        }
        case "rotatex": {
            var xc = centerOf(e);
            var cx = Math.cos(((e.end - e.start) * f + e.start) * Math.PI / 180);
            ef.m = U.scaleAbout(1, cx, 0, xc[0]);
            break;
        }
        case "rotatey": {
            var yc = centerOf(e);
            var cy = Math.cos(((e.end - e.start) * f + e.start) * Math.PI / 180);
            ef.m = U.scaleAbout(cy, 1, yc[0], 0);
            break;
        }
        }
    }

    // --- CGUIControl -----------------------------------------------------

    function getAnim(type, checkConditions) {
        for (var i = 0; i < anims.length; i++) {
            var a = anims[i];
            if (a.type === type && (!checkConditions || !a.cond || a.cond.value))
                return a;
        }
        return null;
    }

    function isAnimating(type) {
        for (var i = 0; i < anims.length; i++) {
            var a = anims[i];
            if (a.type === type && (a.queued === 1 || a.process === 1))
                return true;
            if (a.type === -type && (a.queued === 2 || a.process === 2))
                return true;
        }
        return false;
    }

    function updateStates(type, process, state) {
        if (type === tVisible) {
            if (process === 2) {
                if (state === 3)
                    visibleState = 0;
            } else if (process === 1) {
                visibleState = state === 1 ? 1 : (skinVisible ? 2 : 0);
            }
        } else if (type === tHidden) {
            if (process === 1)
                visibleState = state === 3 ? 0 : 2;
            else if (process === 2)
                visibleState = skinVisible ? 2 : 0;
        } else if (type === tWindowOpen) {
            if (process === 1)
                visibleState = state === 1 ? 1 : (skinVisible ? 2 : 0);
        }
    }

    function resetType(type) {
        for (var i = 0; i < anims.length; i++)
            if (anims[i].type === type)
                resetAnim(anims[i]);
    }

    function checkAnimation(type) {
        if (visibleState !== 2) {
            if (type === tWindowClose) {
                resetType(tWindowOpen);
                return false;
            }
            if (type === tHidden && !isAnimating(tVisible)) {
                updateStates(type, 1, 3);
                return false;
            }
            if (type === tWindowOpen)
                return false;
        }
        return true;
    }

    function queue(type) {
        if (!checkAnimation(type))
            return;
        var reverse = getAnim(-type, false);
        var forward = getAnim(type, true);
        if (reverse && reverse.reversible && (reverse.state === 2 || reverse.state === 1)) {
            reverse.queued = 2;
            if (forward) resetAnim(forward);
        } else if (forward) {
            forward.queued = 1;
            if (reverse) resetAnim(reverse);
        } else {
            if (reverse) resetAnim(reverse);
            updateStates(type, 1, 3);
        }
        wake();
    }

    function conditionsChanged() {
        if (!started)
            return;
        for (var i = 0; i < anims.length; i++) {
            var a = anims[i];
            if (a.type !== tConditional || !a.cond)
                continue;
            var c = a.cond.value;
            if (c && !a.lastCondition)
                a.queued = 1;
            else if (!c && a.lastCondition) {
                if (a.reversible) a.queued = 2;
                else resetAnim(a);
            }
            a.lastCondition = c;
        }
        wake();
    }

    // guilib does not process the children of a hidden group
    readonly property bool frozen: target && target.parent ? !target.parent.visible : false
    onFrozenChanged: if (started && !frozen) wake()

    function wake() {
        if (frozen) {
            sleep();
            return;
        }
        if (!active) {
            active = true;
            KClock.users++;
            KClock.tick.connect(an.frame);
        }
        frame();
    }

    function sleep() {
        if (active) {
            active = false;
            KClock.users--;
            KClock.tick.disconnect(an.frame);
        }
    }

    function frame() {
        var time = KClock.now;
        var m = U.identity();
        var alpha = 1;
        var busy = false;
        for (var i = 0; i < anims.length; i++) {
            var a = anims[i];
            step(a, time);
            updateStates(a.type, a.process, a.state);
            if (a.process !== 0)
                calculate(a);
            if (a.state === 3) {
                a.process = 0;
                a.queued = 0;
            }
            if (a.state !== 0) {
                for (var j = 0; j < a.effects.length; j++) {
                    m = U.mul(m, a.effects[j].m);
                    alpha *= a.effects[j].a;
                }
            }
            // a hidden control's repeating animation needs no frames
            if ((a.process !== 0 || a.queued !== 0) && !(a.repeat && visibleState === 0))
                busy = true;
        }
        apply(m, alpha);
        if (!busy || frozen)
            sleep();
    }

    function apply(m, alpha) {
        an.alpha = alpha;
        // into the item's own frame: T(-kodiX, -kodiY) * m * T(kodiX, kodiY)
        var local = U.mul(U.translate(-kodiX, -kodiY), U.mul(m, U.translate(kodiX, kodiY)));
        var ident = U.isIdentity(local);
        transform.matrix = U.toMatrix4x4(local);
        if (ident !== target.transformIsIdentity) {
            target.transformIsIdentity = ident;
            target.transform = ident ? [] : [transform];
        }
    }

    function start() {
        setup();
        visibleState = skinVisible ? 2 : 0;
        for (var i = 0; i < anims.length; i++) {
            var a = anims[i];
            if (a.type === tConditional) {
                a.lastCondition = a.cond ? a.cond.value : false;
                if (a.lastCondition) applyAnim(a);
                else resetAnim(a);
            }
        }
        started = true;
        if (focused)
            queue(tFocus);
        wake();
    }

    onSkinVisibleChanged: if (started) queue(skinVisible ? tVisible : tHidden)
    onFocusedChanged: if (started) queue(focused ? tFocus : tUnfocus)
    onWindowOpenChanged: if (started) queue(windowOpen ? tWindowOpen : tWindowClose)

    Component.onDestruction: sleep()
}
