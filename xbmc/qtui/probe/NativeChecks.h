/*
 *  Copyright (C) 2026 Team Kodi
 *  This file is part of Kodi - https://kodi.tv
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *  See LICENSES/README.md for more information.
 */

#pragma once

#include "QtUiBackend.h"

#include <cstdint>
#include <functional>
#include <map>
#include <string>
#include <tuple>
#include <utility>
#include <vector>

namespace KODI::QTUI
{
class CQtUiHost;
}

namespace NATIVE_PROBE
{

//! The native window part of the probe's backend: lists, item actions, built-ins, strings.
class CNativeBackend
{
public:
  struct List
  {
    std::vector<KODI::QTUI::ListItem> items;
    std::map<std::string, std::string> labels; //!< "<row>:<label>" -> value
    uint32_t generation{0};
    bool updating{false};
  };

  std::map<std::string, List> lists; //!< by path
  std::vector<std::tuple<std::string, int, KODI::QTUI::ItemAction>> actions; //!< path, row, action
  std::vector<std::pair<int, std::string>> builtins; //!< window, built-in
  std::vector<int> localized;
  int opened{0};
  int closed{0};

  int OpenList(int windowId, const KODI::QTUI::ListSpec& spec);
  void CloseList(int handle);
  KODI::QTUI::ListState GetListState(int handle);
  std::vector<KODI::QTUI::ListItem> GetListItems(int handle);
  std::string GetListItemLabel(int handle, int row, const std::string& label);
  bool DoListItemAction(int handle, int row, KODI::QTUI::ItemAction action);
  bool ExecuteBuiltin(int windowId, const std::string& builtin);
  std::string Localize(int id);

private:
  std::map<int, std::string> m_handles;
  int m_next{1};
};

struct SRgba
{
  int r, g, b, a;
};

//! What the checks need of the probe.
struct SProbe
{
  KODI::QTUI::CQtUiHost& host;
  CNativeBackend& backend;
  std::function<void(bool ok, const char* what, const std::string& detail)> check;
  std::function<SRgba(int x, int y)> pixel;     //!< at a point of the scene, in output pixels
  std::function<int()> settle;                  //!< frames until idle; \return frames drawn
  std::function<int(int frames)> countDraws;
  std::function<void(int64_t ms)> advance;      //!< frames for ms of the host's clock
  std::function<std::pair<int, int>(const std::string& url)> imageRequest;
  std::function<bool()> loadedOnMainThread;
  std::function<void(const std::string& condition, bool value)> setBool;
  int width;
  int height;
};

void Run(SProbe& probe);

} // namespace NATIVE_PROBE
