/*
 *  Copyright (C) 2026 Team Kodi
 *  This file is part of Kodi - https://kodi.tv
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *  See LICENSES/README.md for more information.
 */

#pragma once

#include <functional>
#include <string>

namespace KODI::QTUI
{

enum class LogLevel
{
  WARNING,
  ERROR,
};

using LogSink = std::function<void(LogLevel level, const std::string& message)>;

//! Where the host's warnings and errors go: stderr until set. Set before a host is made.
void SetLogSink(LogSink sink);
void Log(LogLevel level, const std::string& message);

} // namespace KODI::QTUI
