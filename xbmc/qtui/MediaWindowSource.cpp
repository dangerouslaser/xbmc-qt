/*
 *  Copyright (C) 2026 Team Kodi
 *  This file is part of Kodi - https://kodi.tv
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *  See LICENSES/README.md for more information.
 */

#include "MediaWindowSource.h"

#include "FileItem.h"
#include "FileItemList.h"
#include "ServiceBroker.h"
#include "StateHooks.h"
#include "URL.h"
#include "ViewHooks.h"
#include "dialogs/GUIDialogBusy.h"
#include "guilib/GUIComponent.h"
#include "guilib/GUIMessage.h"
#include "guilib/GUIWindowManager.h"
#include "guilib/IGUIContainer.h"
#include "guilib/WindowIDs.h"
#include "input/actions/Action.h"
#include "input/keymaps/keyboard/KeyIDs.h"
#include "threads/Thread.h"
#include "utils/CharsetConverter.h"
#include "utils/StringUtils.h"
#include "utils/URIUtils.h"
#include "view/GUIViewControl.h"
#include "windows/GUIMediaWindow.h"

#include <array>
#include <string>
#include <unordered_map>

using namespace KODI::QTUI;

namespace
{

//! What a window's view control was last given; on the GUI thread.
struct SView
{
  const CGUIViewControl* view{nullptr};
  //! without the parent folder item, which a native view does not show (Back is its action)
  std::vector<std::shared_ptr<CFileItem>> items;
  int first{0}; //!< the view's row of items[0]: 1 after a parent folder item
  bool leaveParent{false}; //!< the view's selection is the parent folder item
  bool cancel{false}; //!< the fetch running is to be cancelled
  MediaWindowState state;
  uint32_t changes{1};
  uint32_t binds{0}; //!< changes with items
  uint32_t bound{0}; //!< counts VIEW_BOUND
  bool cleared{false};
  int sources{0};
};

std::unordered_map<int, SView>& Views()
{
  // never destroyed: view controls may go after static destruction began
  static auto* views = new std::unordered_map<int, SView>;
  return *views;
}

SView* FindView(int windowId)
{
  auto& views = Views();
  const auto it = views.find(windowId);
  return it != views.end() ? &it->second : nullptr;
}

const std::string& TypeName(int type)
{
  static const std::array<std::string, VIEW_TYPE_MAX> names{
      "none", "list", "icon", "biglist", "bigicon", "wide",
      "bigwide", "wrap", "bigwrap", "info", "biginfo", "auto"};
  static const std::string none;
  return type >= 0 && type < VIEW_TYPE_MAX ? names[type] : none;
}

CGUIWindow* Window(int windowId)
{
  return CServiceBroker::GetGUI()->GetWindowManager().GetWindow(windowId);
}

void ReadViews(SView& entry, const CGUIViewControl& view, int windowId)
{
  CGUIWindow* window = Window(windowId);
  MediaWindowState& state = entry.state;
  state.views.clear();
  state.view = {};
  const int current = view.GetCurrentControl();
  for (int i = 0; i < view.GetViewModeCount(); ++i)
  {
    const int mode = view.GetViewModeNumber(i);
    ViewInfo& info = state.views.emplace_back(ViewInfo{mode & 0xffff, TypeName(mode >> 16), {}});
    const CGUIControl* control = window ? window->GetControl(info.id) : nullptr;
    if (control && control->IsContainer())
      info.label = static_cast<const IGUIContainer*>(control)->GetLabel();
    if (info.id == current)
      state.view = info;
  }
}

void ReadDirectory(SView& entry, const CFileItemList& items)
{
  MediaWindowState& state = entry.state;
  state.path = items.GetPath();
  state.label = items.GetLabel();
  state.content = items.GetContent();
  const auto& art = items.GetArt();
  state.art.assign(art.begin(), art.end());
  state.properties.clear();
  for (const auto& [name, value] : items.GetProperties())
    state.properties.emplace_back(name, value.asString());
}

//! The path without its options (a filter, ...), to compare where the window went.
std::string Directory(const std::string& path)
{
  CURL url(path);
  url.SetOptions("");
  std::string directory = url.Get();
  URIUtils::AddSlashAtEnd(directory);
  return directory;
}

Navigation NavigationOf(const std::string& from, const std::string& to)
{
  if (from.empty())
    return Navigation::Jump;
  if (StringUtils::StartsWith(to, from))
    return Navigation::Down;
  if (StringUtils::StartsWith(from, to))
    return Navigation::Up;
  return Navigation::Jump;
}

//! As CGUIBaseContainer::UpdateScrollByLetter() makes its letter offsets.
void ReadLetters(SView& entry)
{
  std::vector<LetterInfo>& letters = entry.state.letters;
  letters.clear();
  for (size_t i = 0; i < entry.items.size(); ++i)
  {
    std::wstring character = entry.items[i]->GetSortLabel().substr(0, 1);
    StringUtils::ToUpper(character);
    std::string letter;
    g_charsetConverter.wToUTF8(character, letter);
    if (letters.empty() || letters.back().letter != letter)
      letters.push_back({std::move(letter), static_cast<int>(i)});
  }
}

void Changed(SView& entry)
{
  ++entry.changes;
  if (entry.sources > 0)
    NotifyStateChanged(STATE_MEDIA_WINDOW);
}

int RowOf(const std::vector<std::shared_ptr<CFileItem>>& items, const CFileItem* item, int hint)
{
  if (hint >= 0 && hint < static_cast<int>(items.size()) && items[hint].get() == item)
    return hint;
  for (size_t i = 0; i < items.size(); ++i)
  {
    if (items[i].get() == item)
      return static_cast<int>(i);
  }
  return -1;
}

} // namespace

void KODI::QTUI::OnViewControl(const CGUIViewControl& view,
                               int windowId,
                               const CFileItemList* items,
                               unsigned int change)
{
  auto& views = Views();
  if (change & VIEW_GONE)
  {
    const auto it = views.find(windowId);
    if (it == views.end() || it->second.view != &view)
      return;
    if (it->second.sources == 0)
      views.erase(it);
    else
    {
      SView& entry = it->second;
      entry.view = nullptr;
      entry.items.clear();
      entry.first = 0;
      entry.leaveParent = false;
      entry.state = {};
      ++entry.changes;
      ++entry.binds;
      entry.cleared = true;
    }
    return;
  }
  if (windowId == WINDOW_INVALID)
    return;

  SView& entry = views[windowId];
  entry.view = &view;
  if (change & VIEW_CLEARED)
  {
    // a native view keeps showing the rows until the window gives it new ones
    entry.cleared = true;
    if (entry.sources == 0)
    {
      entry.items.clear();
      ++entry.binds;
    }
    return;
  }

  if ((change & VIEW_BOUND) && items)
  {
    entry.cleared = false;
    entry.first = !items->IsEmpty() && items->Get(0)->IsParentFolder() ? 1 : 0;
    entry.items.assign(items->cbegin() + entry.first, items->cend());
    ++entry.binds;
    ++entry.bound;
    const std::string from = entry.state.path.empty() ? "" : Directory(entry.state.path);
    const std::string to = Directory(items->GetPath());
    if (to != from)
    {
      entry.state.navigation = NavigationOf(from, to);
      ++entry.state.navigationSequence;
    }
    ReadDirectory(entry, *items);
    ReadLetters(entry);
  }
  if (change & (VIEW_BOUND | VIEW_SHOWN))
    ReadViews(entry, view, windowId);
  const int selected = view.GetSelectedItem() - entry.first;
  entry.leaveParent = selected < 0 && !entry.items.empty();
  entry.state.selected = entry.leaveParent ? 0 : selected;
  if (change & (VIEW_BOUND | VIEW_SELECTED))
    ++entry.state.selectSequence;
  Changed(entry);
}

bool KODI::QTUI::WaitForDirectory(int windowId,
                                  IRunnable& job,
                                  const std::function<void()>& render)
{
  CGUIWindowManager& windowManager = CServiceBroker::GetGUI()->GetWindowManager();
  const CGUIWindow* window = windowManager.GetWindow(windowId);
  SView* entry = FindView(windowId);
  if (!window || !entry || entry->sources == 0 || !windowManager.IsNativeQtUi(*window))
    return CGUIDialogBusy::Wait(&job, 100, true);

  entry->state.loading = true;
  entry->cancel = false;
  Changed(*entry);
  // the fetch runs on a thread of its own, as under the busy dialog, while the window is drawn
  bool cancelled = false;
  CThread thread(&job, "QtUiDirectory");
  thread.Create();
  while (!thread.Join(std::chrono::milliseconds(1)))
  {
    render();
    // the window may have been closed meanwhile
    entry = FindView(windowId);
    if (!cancelled && entry && entry->cancel)
    {
      job.Cancel();
      cancelled = true;
    }
  }
  if ((entry = FindView(windowId)))
  {
    entry->state.loading = false;
    entry->cancel = false;
    Changed(*entry);
  }
  return !cancelled;
}

uint32_t KODI::QTUI::ViewBindCount(int windowId)
{
  const SView* entry = FindView(windowId);
  return entry ? entry->bound : 0;
}

CMediaWindowSource::CMediaWindowSource(int windowId) : m_windowId(windowId)
{
  ++Views()[windowId].sources;
}

CMediaWindowSource::~CMediaWindowSource()
{
  SView* entry = FindView(m_windowId);
  if (!entry || --entry->sources > 0)
    return;
  if (!entry->view)
    Views().erase(m_windowId);
  else if (entry->cleared)
  {
    entry->items.clear();
    ++entry->binds;
  }
}

bool CMediaWindowSource::Take(MediaWindowState& state,
                              std::vector<std::shared_ptr<CFileItem>>& items,
                              bool& bound)
{
  bound = false;
  SView* entry = FindView(m_windowId);
  if (!entry || entry->changes == m_changes)
    return false;
  if (entry->leaveParent)
  {
    entry->leaveParent = false;
    Select(entry->items.front().get(), 0);
  }
  m_changes = entry->changes;
  const ListState list = state.list;
  state = entry->state;
  state.list = list;
  if (entry->binds != m_binds)
  {
    m_binds = entry->binds;
    items = entry->items;
    bound = true;
  }
  return true;
}

bool CMediaWindowSource::Select(const CFileItem* item, int hint)
{
  SView* entry = FindView(m_windowId);
  if (!entry || !entry->view)
    return false;
  const int row = RowOf(entry->items, item, hint);
  CGUIWindow* window = Window(m_windowId);
  const int viewId = entry->view->GetCurrentControl();
  CGUIControl* control = window && row >= 0 ? window->GetControl(viewId) : nullptr;
  if (!control)
    return false;
  // straight to the container, as its own navigation moves it
  CGUIMessage message(GUI_MSG_ITEM_SELECT, m_windowId, viewId, row + entry->first);
  control->OnMessage(message);
  // not a selection of the window's: the sequence stays
  entry->state.selected = row;
  return true;
}

bool CMediaWindowSource::Act(const CFileItem* item, int hint, int action)
{
  if (!Select(item, hint))
    return false;
  const SView* entry = FindView(m_windowId);
  auto* window = dynamic_cast<CGUIMediaWindow*>(Window(m_windowId));
  if (!window)
    return false;
  // the window acts on its own list: not while that differs from the one shown
  const int row = entry->state.selected + entry->first;
  const CFileItemList& shown = window->CurrentDirectory();
  if (entry->view->GetSelectedItem() != row || row >= shown.Size() || shown.Get(row).get() != item)
    return false;
  CGUIMessage message(GUI_MSG_CLICKED, entry->view->GetCurrentControl(), m_windowId, action);
  return window->OnMessage(message);
}

void CMediaWindowSource::CancelLoad()
{
  if (SView* entry = FindView(m_windowId); entry && entry->state.loading)
    entry->cancel = true;
}

bool CMediaWindowSource::SendAction(int action, const std::string& text)
{
  SView* entry = FindView(m_windowId);
  CGUIWindow* window = Window(m_windowId);
  CGUIControl* control =
      entry && entry->view && window ? window->GetControl(entry->view->GetCurrentControl()) : nullptr;
  if (!control || !control->IsContainer())
    return false;
  std::wstring unicode;
  g_charsetConverter.utf8ToW(text, unicode);
  const CAction message = action == KEY_UNICODE && !unicode.empty() ? CAction(action, unicode[0])
                                                                       : CAction(action);
  if (!control->OnAction(message))
    return false;
  // the container moved its selection, as the window would have it move
  const int selected = entry->view->GetSelectedItem() - entry->first;
  entry->leaveParent = selected < 0 && !entry->items.empty();
  entry->state.selected = entry->leaveParent ? 0 : selected;
  ++entry->state.selectSequence;
  Changed(*entry);
  return true;
}
