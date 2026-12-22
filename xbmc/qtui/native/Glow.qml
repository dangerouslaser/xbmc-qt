/*
 *  Copyright (C) 2026 Team Kodi
 *  This file is part of Kodi - https://kodi.tv
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *  See LICENSES/README.md for more information.
 */

import QtQuick

// The light an artwork casts around it, in the artwork's colours. It
// extends beyond the artwork by spread on every side.
ShaderEffect {
    id: glow

    // An Artwork
    property Item artwork
    property real spread: 90
    property real strength: 0.85

    readonly property real cardWidth: artwork ? artwork.width : 0
    readonly property real cardHeight: artwork ? artwork.height : 0

    width: cardWidth + 2 * spread
    height: cardHeight + 2 * spread
    visible: artwork !== null && artwork.loaded && strength > 0

    property size size: Qt.size(width, height)
    property rect box: Qt.rect(spread, spread, cardWidth, cardHeight)
    property rect crop: artwork ? artwork.crop : Qt.rect(0, 0, 1, 1)
    property real radius: Style.radius
    // Without an artwork, an empty image: a ShaderEffect warns about null.
    property var source: artwork ? artwork.image : nothing
    Image { id: nothing; visible: false }

    fragmentShader: "shaders/glow.frag.qsb"

    // Soft enough to render at a third of its size; the layer is redrawn when
    // the light changes, not when it moves with focus.
    layer.enabled: true
    layer.textureSize: Qt.size(width / 3, height / 3)
    layer.smooth: true
}
