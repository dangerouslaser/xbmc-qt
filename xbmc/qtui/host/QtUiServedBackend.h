/*
 *  Copyright (C) 2026 Team Kodi
 *  This file is part of Kodi - https://kodi.tv
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *  See LICENSES/README.md for more information.
 */

#pragma once

#include "QtUiBackend.h"
#include "QtUiContext.h"
#include "QtUiThread.h"

#include <type_traits>

namespace KODI::QTUI
{

//! The application's backend as the Qt thread sees it: every call is answered on the driver.
class CServedBackend : public IBackend
{
  // Declared first: the methods below deduce their results from it.
  template<typename F>
  auto Serve(const char* name, F&& work, const std::string& detail = {})
  {
    if (UnscheduledTraceEnabled() && m_thread.OnThread() && !m_thread.InCall())
      TraceUnscheduled(name, detail);
    using Result = std::invoke_result_t<F>;
    if constexpr (std::is_void_v<Result>)
      m_thread.Serve(work, name);
    else
    {
      Result result{};
      m_thread.Serve([&] { result = work(); }, name);
      return result;
    }
  }

public:
  CServedBackend(IBackend& backend, CQtUiThread& thread) : m_backend(backend), m_thread(thread) {}

  int RegisterBool(int windowId, const std::string& expression) override
  {
    return Serve(
        __func__, [&] { return m_backend.RegisterBool(windowId, expression); }, expression);
  }
  bool GetBool(int handle, const ItemRef& item) override
  {
    return Serve(__func__, [&] { return m_backend.GetBool(handle, item); });
  }
  int RegisterLabel(int windowId, const std::string& label, const std::string& fallback) override
  {
    return Serve(__func__, [&] { return m_backend.RegisterLabel(windowId, label, fallback); });
  }
  int RegisterImage(int windowId, const std::string& label, const std::string& fallback) override
  {
    return Serve(__func__, [&] { return m_backend.RegisterImage(windowId, label, fallback); });
  }
  std::string GetLabel(int handle, const ItemRef& item) override
  {
    return Serve(__func__, [&] { return m_backend.GetLabel(handle, item); });
  }
  bool UpdateLabel(int handle, const ItemRef& item, std::string& label, uint64_t& stamp) override
  {
    return Serve(__func__, [&] { return m_backend.UpdateLabel(handle, item, label, stamp); });
  }
  ControlState GetControl(int windowId, int controlId) override
  {
    return Serve(__func__, [&] { return m_backend.GetControl(windowId, controlId); });
  }
  WindowState GetWindow(int windowId) override
  {
    return Serve(__func__, [&] { return m_backend.GetWindow(windowId); });
  }
  ContainerState GetContainer(int windowId, int controlId) override
  {
    return Serve(__func__, [&] { return m_backend.GetContainer(windowId, controlId); });
  }
  std::vector<ChildInfo> GetChildren(int windowId, int groupId) override
  {
    return Serve(__func__, [&] { return m_backend.GetChildren(windowId, groupId); });
  }
  uint32_t GetColor(const std::string& name) override
  {
    return Serve(__func__, [&] { return m_backend.GetColor(name); });
  }
  //! Called on worker threads, as before.
  bool LoadImage(const std::string& url, int maxWidth, int maxHeight, Image& image) override
  {
    return m_backend.LoadImage(url, maxWidth, maxHeight, image);
  }
  int OpenList(int windowId, const ListSpec& spec) override
  {
    return Serve(__func__, [&] { return m_backend.OpenList(windowId, spec); });
  }
  bool Later(std::function<void()> work) override
  {
    if (!m_thread.OnThread() || m_thread.InCall())
      return false;
    m_thread.Defer(std::move(work));
    return true;
  }
  int OpenWindowItems(int windowId, int controlId) override
  {
    return Serve(__func__, [&] { return m_backend.OpenWindowItems(windowId, controlId); });
  }
  void ClickControl(int windowId, int controlId) override
  {
    Serve(__func__, [&] { m_backend.ClickControl(windowId, controlId); });
  }
  void DoControlAction(int windowId, int controlId, int action, const std::string& text) override
  {
    Serve(__func__, [&] { m_backend.DoControlAction(windowId, controlId, action, text); });
  }
  void CloseList(int handle) override
  {
    Serve(__func__, [&] { m_backend.CloseList(handle); });
  }
  std::vector<ItemRow> GetListItems(int handle) override
  {
    return Serve(__func__, [&] { return m_backend.GetListItems(handle); });
  }
  bool GetListItem(int handle, int row, ItemData& item) override
  {
    return Serve(__func__, [&] { return m_backend.GetListItem(handle, row, item); });
  }
  std::string GetListItemLabel(int handle, int row, const std::string& label) override
  {
    return Serve(
        __func__, [&] { return m_backend.GetListItemLabel(handle, row, label); }, label);
  }
  bool DoListItemAction(int handle, int row, int action) override
  {
    return Serve(__func__, [&] { return m_backend.DoListItemAction(handle, row, action); });
  }
  int TranslateAction(const std::string& name) override
  {
    return Serve(__func__, [&] { return m_backend.TranslateAction(name); });
  }
  int RequestItemDetails(const std::string& mediaType, int dbId) override
  {
    return Serve(__func__, [&] { return m_backend.RequestItemDetails(mediaType, dbId); });
  }
  int OpenMediaWindow(int windowId) override
  {
    return Serve(__func__, [&] { return m_backend.OpenMediaWindow(windowId); });
  }
  void SelectMediaItem(int handle, int row) override
  {
    Serve(__func__, [&] { m_backend.SelectMediaItem(handle, row); });
  }
  void CancelMediaLoad(int handle) override
  {
    Serve(__func__, [&] { m_backend.CancelMediaLoad(handle); });
  }
  void SendMediaAction(int handle, int action, const std::string& text) override
  {
    Serve(__func__, [&] { m_backend.SendMediaAction(handle, action, text); });
  }
  void SendMediaCommand(int handle,
                        MediaCommand command,
                        int value,
                        const std::string& text) override
  {
    Serve(__func__, [&] { m_backend.SendMediaCommand(handle, command, value, text); });
  }
  int OpenTv(bool radio) override
  {
    return Serve(__func__, [&] { return m_backend.OpenTv(radio); });
  }
  void CloseTv(int handle) override
  {
    Serve(__func__, [&] { m_backend.CloseTv(handle); });
  }
  void SetTvGroup(int handle, int groupId) override
  {
    Serve(__func__, [&] { m_backend.SetTvGroup(handle, groupId); });
  }
  void WantTvGuide(int handle,
                   const std::vector<int64_t>& channels,
                   int64_t from,
                   int64_t to) override
  {
    Serve(__func__, [&] { m_backend.WantTvGuide(handle, channels, from, to); });
  }
  void ActOnTv(int handle, int64_t channel, unsigned int programme, TvAction action) override
  {
    Serve(__func__, [&] { m_backend.ActOnTv(handle, channel, programme, action); });
  }
  bool ExecuteBuiltin(int windowId, const std::string& builtin) override
  {
    return Serve(__func__, [&] { return m_backend.ExecuteBuiltin(windowId, builtin); });
  }
  std::string ExpandCondition(const std::string& condition) override
  {
    return Serve(__func__, [&] { return m_backend.ExpandCondition(condition); });
  }
  bool SetSetting(const std::string& id, const std::string& value) override
  {
    return Serve(__func__, [&] { return m_backend.SetSetting(id, value); });
  }
  std::string Localize(int id) override
  {
    return Serve(__func__, [&] { return m_backend.Localize(id); });
  }
  std::vector<std::pair<int, std::string>> GetStrings() override
  {
    return Serve(__func__, [&] { return m_backend.GetStrings(); });
  }
  void SubscribeState(uint32_t domains) override
  {
    Serve(__func__, [&] { m_backend.SubscribeState(domains); });
  }
  StateValue WatchState(const StateKey& key) override
  {
    return Serve(__func__, [&] { return m_backend.WatchState(key); });
  }
  //! Not served: the backend queues it on any thread, so the Qt thread never waits for it.
  void SendPlayerCommand(const PlayerCommand& command) override
  {
    m_backend.SendPlayerCommand(command);
  }
  bool TakeStateChanges(StateBatch& batch) override
  {
    return Serve(__func__, [&] { return m_backend.TakeStateChanges(batch); });
  }
  //! Not served: the backend keeps it for the main loop, so the Qt thread never waits for it.
  void SetVideoArea(int windowId, float x, float y, float width, float height) override
  {
    m_backend.SetVideoArea(windowId, x, y, width, height);
  }

private:
  IBackend& m_backend;
  CQtUiThread& m_thread;
};

} // namespace KODI::QTUI
