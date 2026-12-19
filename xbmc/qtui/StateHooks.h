/*
 *  Copyright (C) 2026 Team Kodi
 *  This file is part of Kodi - https://kodi.tv
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *  See LICENSES/README.md for more information.
 */

#pragma once

// Lets Kodi's code tell the Qt UI that state it follows changed, from any thread: it only sets
// a bit, without locks, and is safe at any time of the process's life.

#ifdef HAVE_QTUI

#include "qtui/host/QtUiBackend.h"

namespace KODI::QTUI
{
void NotifyStateChanged(uint32_t domains);
}

#define QTUI_STATE_CHANGED(domain) KODI::QTUI::NotifyStateChanged(KODI::QTUI::STATE_##domain)

#else

#define QTUI_STATE_CHANGED(domain) ((void)0)

#endif
