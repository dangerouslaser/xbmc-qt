/*
 *  Copyright (C) 2026 Team Kodi
 *  This file is part of Kodi - https://kodi.tv
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *  See LICENSES/README.md for more information.
 */

#include "QtUiLog.h"

#include <cstdio>
#include <utility>

namespace
{
KODI::QTUI::LogSink g_sink;
} // namespace

void KODI::QTUI::SetLogSink(LogSink sink)
{
  g_sink = std::move(sink);
}

void KODI::QTUI::Log(LogLevel level, const std::string& message)
{
  if (g_sink)
    g_sink(level, message);
  else
    std::fprintf(stderr, "QtUi %s: %s\n", level == LogLevel::ERROR ? "error" : "warning",
                 message.c_str());
}
