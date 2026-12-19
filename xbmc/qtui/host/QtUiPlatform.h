/*
 *  Copyright (C) 2026 Team Kodi
 *  This file is part of Kodi - https://kodi.tv
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *  See LICENSES/README.md for more information.
 */

#pragma once

namespace KODI::QTUI
{

//! Name of the Qt platform plugin that renders into a context shared with the host's.
inline constexpr const char* PLATFORM_NAME = "kodi";

/*!
 * \brief Hand the host's EGL display and context to the platform plugin.
 *
 * Every OpenGL context Qt creates afterwards has \p eglContext's config and, with \p share,
 * shares objects with it. Must be called before QGuiApplication is constructed.
 */
void SetPlatformHost(
    void* eglDisplay, void* eglContext, int glesMajor, int glesMinor, bool share = true);

} // namespace KODI::QTUI
