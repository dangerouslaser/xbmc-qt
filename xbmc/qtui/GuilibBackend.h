/*
 *  Copyright (C) 2026 Team Kodi
 *  This file is part of Kodi - https://kodi.tv
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *  See LICENSES/README.md for more information.
 */

#pragma once

#include "guilib/guiinfo/GUIInfoLabel.h"
#include "interfaces/info/InfoBool.h"
#include "qtui/host/QtUiBackend.h"

#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

class CGUIBaseContainer;
class CGUIControl;
class CGUIListItem;
class CGUIWindow;
class CGUIWindowManager;
class CXBTFReader;

namespace KODI::QTUI
{

/*!
 * \brief Answers the Qt Quick scene's questions from guilib's control trees.
 *
 * Everything but LoadImage() runs on the GUI thread, from CQtUiHost::Frame().
 */
class CGuilibBackend : public IBackend
{
public:
  explicit CGuilibBackend(CGUIWindowManager& windowManager);
  ~CGuilibBackend() override;

  //! Reads where the skin's textures are; on the GUI thread, with the skin loaded.
  void LoadSkin();
  //! Drops everything that refers to the skin, before the info manager forgets it.
  void UnloadSkin();
  //! Forgets what was looked up during the previous frame.
  void BeginFrame();

  int RegisterBool(int windowId, const std::string& expression) override;
  bool GetBool(int handle, const ItemRef& item) override;
  int RegisterLabel(int windowId, const std::string& label, const std::string& fallback) override;
  int RegisterImage(int windowId, const std::string& label, const std::string& fallback) override;
  std::string GetLabel(int handle, const ItemRef& item) override;
  bool UpdateLabel(int handle,
                   const ItemRef& item,
                   std::string& label,
                   uint64_t& stamp) override;
  ControlState GetControl(int windowId, int controlId) override;
  WindowState GetWindow(int windowId) override;
  ContainerState GetContainer(int windowId, int controlId) override;
  std::vector<ChildInfo> GetChildren(int windowId, int groupId) override;
  uint32_t GetColor(const std::string& name) override;
  bool LoadImage(const std::string& url, int maxWidth, int maxHeight, Image& image) override;

private:
  // Item layouts create their controls with parent 0, so what they show is evaluated with context
  // window 0 (the topmost modal dialog, else the active window); their items are in windowId.
  struct Bool
  {
    int windowId;
    std::string expression;
    INFO::InfoPtr info;
    INFO::InfoPtr itemInfo; //!< in context 0, made when an item layout first asks
  };

  struct Label
  {
    int windowId;
    bool image;
    std::string label;
    std::string fallback;
    KODI::GUILIB::GUIINFO::CGUIInfoLabel info;
    std::optional<KODI::GUILIB::GUIINFO::CGUIInfoLabel> itemInfo; //!< as Bool::itemInfo
  };

  //! The controls of an id in a window, kept while no lookup changes.
  struct Lookup
  {
    const CGUIWindow* window{nullptr};
    unsigned int generation{0};
    std::vector<CGUIControl*> controls;
  };

  struct Container
  {
    std::vector<const CGUIListItem*> items;
    uint32_t generation{0};
  };

  struct Bundle
  {
    std::string path;
    std::unique_ptr<CXBTFReader> reader;
    bool opened{false};
  };

  const std::string& LabelOf(int handle, const ItemRef& item);
  const std::string& LabelOf(int handle, const CGUIListItem* item);
  const KODI::GUILIB::GUIINFO::CGUIInfoLabel& ItemLayoutInfo(Label& entry);
  int Register(int windowId, const std::string& label, const std::string& fallback, bool image);
  CGUIWindow* FindWindow(int windowId);
  CGUIControl* FindControl(int windowId, int controlId);
  CGUIBaseContainer* FindContainer(int windowId, int containerId);
  const CGUIListItem* FindItem(int windowId, const ItemRef& item);
  bool LoadBundled(const std::string& name, Image& image);

  CGUIWindowManager& m_windowManager;

  std::vector<Bool> m_bools;
  std::map<std::pair<int, std::string>, int> m_boolHandles;
  std::vector<Label> m_labels;
  std::map<std::pair<int, std::string>, int> m_labelHandles;
  std::unordered_map<uint64_t, Container> m_containers;
  std::unordered_map<uint64_t, Lookup> m_lookups;

  // lookups of the current frame
  int m_windowId{-1};
  CGUIWindow* m_window{nullptr};
  int m_containerWindowId{-1};
  int m_containerId{-1};
  CGUIBaseContainer* m_container{nullptr};

  std::mutex m_bundleMutex;
  Bundle m_bundles[2]; // the theme's first, as guilib looks them up
};

} // namespace KODI::QTUI
