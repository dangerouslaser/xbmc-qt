/*
 *  Copyright (C) 2026 Team Kodi
 *  This file is part of Kodi - https://kodi.tv
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *  See LICENSES/README.md for more information.
 */

#include "GuilibBackend.h"

#include "ItemFields.h"
#include "MediaWindowSource.h"
#include "TvSource.h"
#include "StateHooks.h"
#include "StateTracker.h"
#include "FileItem.h"
#include "GUIInfoManager.h"
#include "GUIUserMessages.h"
#include "ServiceBroker.h"
#include "TextureCache.h"
#include "URL.h"
#include "addons/Skin.h"
#include "application/ApplicationComponents.h"
#include "application/ApplicationPlayer.h"
#include "cores/VideoSettings.h"
#include "filesystem/SpecialProtocol.h"
#include "guilib/GUIBaseContainer.h"
#include "guilib/GUIButtonControl.h"
#include "guilib/GUIColorButtonControl.h"
#include "guilib/GUIColorManager.h"
#include "guilib/GUIComponent.h"
#include "guilib/GUIControlFactory.h"
#include "guilib/GUIControlGroup.h"
#include "guilib/GUIControlGroupList.h"
#include "guilib/GUIEditControl.h"
#include "guilib/GUILabelControl.h"
#include "guilib/GUIListItem.h"
#include "guilib/GUIProgressControl.h"
#include "guilib/GUIScrollBarControl.h"
#include "guilib/GUISettingsSliderControl.h"
#include "guilib/GUISliderControl.h"
#include "guilib/GUISpinControl.h"
#include "guilib/GUISpinControlEx.h"
#include "guilib/GUITextBox.h"
#include "guilib/GUIToggleButtonControl.h"
#include "guilib/GUIUtils.h"
#include "guilib/GUIWindow.h"
#include "guilib/GUIWindowManager.h"
#include "guilib/Texture.h"
#include "guilib/TextureBundleXBT.h"
#include "guilib/TextureFormats.h"
#include "guilib/TextureManager.h"
#include "guilib/XBTF.h"
#include "guilib/XBTFReader.h"
#include "guilib/listproviders/DirectoryProvider.h"
#include "input/actions/Action.h"
#include "input/actions/ActionIDs.h"
#include "input/actions/ActionTranslator.h"
#include "input/keymaps/keyboard/KeyIDs.h"
#include "jobs/JobManager.h"
#include "media/MediaType.h"
#include "pvr/PVRManager.h"
#include "pvr/guilib/PVRGUIActionsPlayback.h"
#include "qtui/host/ListRows.h"
#include "resources/LocalizeStrings.h"
#include "resources/ResourcesComponent.h"
#include "settings/Settings.h"
#include "settings/SettingsComponent.h"
#include "settings/SubtitlesSettings.h"
#include "settings/lib/Setting.h"
#include "utils/CharsetConverter.h"
#include "utils/StringUtils.h"
#include "utils/URIUtils.h"
#include "utils/XBMCTinyXML.h"
#include "utils/log.h"
#include "video/VideoInfoTag.h"
#include "windowing/GraphicContext.h"
#include "windows/GUIMediaWindow.h"
#include "windowing/WinSystem.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <cstring>
#include <iterator>
#include <optional>
#include <string_view>
#include <unordered_map>

using namespace KODI::QTUI;

namespace
{

//! A library video item whose art Kodi's thumb loader has yet to fill.
bool ArtPending(const CGUIListItem& listItem)
{
  if (!listItem.IsFileItem())
    return false;
  const auto& item = static_cast<const CFileItem&>(listItem);
  return item.HasVideoInfoTag() && item.GetVideoInfoTag()->m_iDbId > -1 &&
         !item.GetProperty("libraryartfilled").asBoolean();
}

const std::string& TypeName(CGUIControl::GUICONTROLTYPES type)
{
  static const auto names = []
  {
    std::array<std::string, CGUIControl::GUICONTROL_VISUALISATION + 1> names;
    for (size_t i = 0; i < names.size(); ++i)
      names[i] =
          CGUIControlFactory::TranslateControlType(static_cast<CGUIControl::GUICONTROLTYPES>(i));
    return names;
  }();
  static const std::string none;
  return type >= 0 && static_cast<size_t>(type) < names.size() ? names[type] : none;
}

/*!
 * \brief Convert the formats guilib's textures come in to straight-alpha BGRA, rows top first:
 * those TexturePacker writes and those images decode to.
 */
bool ToBgra(const uint8_t* src,
            size_t pitch,
            uint32_t width,
            uint32_t height,
            KD_TEX_FMT format,
            KD_TEX_SWIZ swizzle,
            bool opaque,
            KODI::QTUI::Image& image)
{
  size_t bpp;
  switch (format)
  {
    case KD_TEX_FMT_SDR_R8:
      bpp = 1;
      if (swizzle != KD_TEX_SWIZ_RRR1 && swizzle != KD_TEX_SWIZ_111R && swizzle != KD_TEX_SWIZ_RRRR)
        return false;
      break;
    case KD_TEX_FMT_SDR_RG8:
      bpp = 2;
      if (swizzle != KD_TEX_SWIZ_RRRG)
        return false;
      break;
    case KD_TEX_FMT_SDR_RGB8:
      bpp = 3;
      break;
    case KD_TEX_FMT_SDR_RGBA8:
    case KD_TEX_FMT_SDR_BGRA8:
      bpp = 4;
      if (swizzle != KD_TEX_SWIZ_RGBA && swizzle != KD_TEX_SWIZ_RGB1)
        return false;
      break;
    default:
      return false;
  }
  if (!src || !width || !height || pitch < width * bpp)
    return false;

  image.width = static_cast<int>(width);
  image.height = static_cast<int>(height);
  image.bgra.resize(static_cast<size_t>(width) * height * 4);

  uint8_t* out = image.bgra.data();
  for (uint32_t y = 0; y < height; ++y)
  {
    const uint8_t* in = src + y * pitch;
    for (uint32_t x = 0; x < width; ++x, in += bpp, out += 4)
    {
      uint8_t b, g, r, a;
      switch (format)
      {
        case KD_TEX_FMT_SDR_R8:
          b = g = r = swizzle == KD_TEX_SWIZ_111R ? 0xff : in[0];
          a = swizzle == KD_TEX_SWIZ_RRR1 ? 0xff : in[0];
          break;
        case KD_TEX_FMT_SDR_RG8:
          b = g = r = in[0];
          a = in[1];
          break;
        case KD_TEX_FMT_SDR_RGB8:
          r = in[0];
          g = in[1];
          b = in[2];
          a = 0xff;
          break;
        case KD_TEX_FMT_SDR_RGBA8:
          r = in[0];
          g = in[1];
          b = in[2];
          a = in[3];
          break;
        default:
          b = in[0];
          g = in[1];
          r = in[2];
          a = in[3];
          break;
      }
      out[0] = b;
      out[1] = g;
      out[2] = r;
      out[3] = opaque || swizzle == KD_TEX_SWIZ_RGB1 ? 0xff : a;
    }
  }
  return true;
}

//! Apply an orientation as CGUITexture does when it draws (0-7: EXIF orientation - 1).
void Orientate(KODI::QTUI::Image& image, int orientation)
{
  if (orientation <= 0 || orientation > 7)
    return;

  const bool flipX = (orientation & 3) == 1 || (orientation & 3) == 2;
  const bool flipY = (orientation & 3) == 2 || (orientation & 3) == 3;
  const bool transpose = (orientation & 4) != 0;
  const int width = transpose ? image.height : image.width;
  const int height = transpose ? image.width : image.height;

  std::vector<uint8_t> out(image.bgra.size());
  for (int y = 0; y < height; ++y)
  {
    for (int x = 0; x < width; ++x)
    {
      const int a = flipX ? width - 1 - x : x;
      const int b = flipY ? height - 1 - y : y;
      const int sx = transpose ? b : a;
      const int sy = transpose ? a : b;
      std::memcpy(&out[(static_cast<size_t>(y) * width + x) * 4],
                  &image.bgra[(static_cast<size_t>(sy) * image.width + sx) * 4], 4);
    }
  }
  image.width = width;
  image.height = height;
  image.bgra = std::move(out);
}

bool FromTexture(const CTexture* texture, KODI::QTUI::Image& image)
{
  if (!texture ||
      !ToBgra(texture->GetPixels(), texture->GetPitch(), texture->GetWidth(), texture->GetHeight(),
              texture->GetTextureFormat(), texture->GetSwizzle(), !texture->HasAlpha(), image))
    return false;
  Orientate(image, texture->GetOrientation());
  return true;
}

//! Runs one task the backend posted to the GUI thread.
constexpr int GUI_MSG_QTUI_TASK = GUI_MSG_USER + 0x5154;

uint64_t KeyOf(int windowId, int controlId)
{
  return (static_cast<uint64_t>(static_cast<uint32_t>(windowId)) << 32) |
         static_cast<uint32_t>(controlId);
}

} // namespace

namespace KODI::QTUI
{

//! A directory provider that marks the state model's lists changed when its jobs or events
//! may have changed it.
class CListProvider : public CDirectoryProvider
{
public:
  using CDirectoryProvider::CDirectoryProvider;
  ~CListProvider() override { Reset(); }

  void OnJobComplete(unsigned int jobID, bool success, CJob* job) override
  {
    CDirectoryProvider::OnJobComplete(jobID, success, job);
    Changed();
  }
  bool OnEventPublished(Topic topic) override
  {
    const bool result = CDirectoryProvider::OnEventPublished(topic);
    Changed();
    return result;
  }

  bool TakeChanged() { return m_changed.exchange(false); }

private:
  void Changed()
  {
    m_changed = true;
    NotifyStateChanged(STATE_LISTS);
  }

  std::atomic<bool> m_changed{true};
};

} // namespace KODI::QTUI

CGuilibBackend::CGuilibBackend(CGUIWindowManager& windowManager)
  : m_windowManager(windowManager), m_state(std::make_unique<CStateTracker>(windowManager))
{
}

CGuilibBackend::~CGuilibBackend() = default;

void CGuilibBackend::LoadSkin()
{
  m_windowManager.RemoveMsgTarget(this);
  m_windowManager.AddMsgTarget(this);

  // as CTextureBundleXBT::OpenBundle() finds them
  const std::string media = CServiceBroker::GetWinSystem()->GetGfxContext().GetMediaDir();
  std::string theme = CServiceBroker::GetSettingsComponent()->GetSettings()->GetString(
      CSettings::SETTING_LOOKANDFEEL_SKINTHEME);
  if (theme.empty() || StringUtils::EqualsNoCase(theme, "SKINDEFAULT"))
    theme.clear();
  else
    theme = CSpecialProtocol::TranslatePathConvertCase(
        URIUtils::AddFileToFolder(media, "media", URIUtils::ReplaceExtension(theme, ".xbt")));

  std::unique_lock lock(m_bundleMutex);
  m_bundles[0] = {theme, nullptr, false};
  m_bundles[1] = {CSpecialProtocol::TranslatePathConvertCase(
                      URIUtils::AddFileToFolder(media, "media", "Textures.xbt")),
                  nullptr, false};
  lock.unlock();

  m_state->Start();
}

void CGuilibBackend::UnloadSkin()
{
  m_state->Stop();
  m_windowManager.RemoveMsgTarget(this);
  m_posted.Clear();
  m_lists.clear();
  m_parked.clear();
  m_itemLabels.clear();
  m_bools.clear();
  m_boolHandles.clear();
  m_labels.clear();
  m_labelHandles.clear();
  m_containers.clear();
  m_lookups.clear();
  BeginFrame();

  std::unique_lock lock(m_bundleMutex);
  for (auto& bundle : m_bundles)
    bundle = {};
}

void CGuilibBackend::BeginFrame()
{
  m_windowId = -1;
  m_window = nullptr;
  m_containerWindowId = -1;
  m_containerId = -1;
  m_container = nullptr;
}

void CGuilibBackend::TrackFrame(unsigned int frameTime,
                                const CGUIWindow* activeWindow,
                                const std::vector<CGUIWindow*>& rendered)
{
  m_state->BeginFrame(frameTime, activeWindow, rendered);
  m_renderedWindows.clear();
  for (const CGUIWindow* window : rendered)
    m_renderedWindows.push_back(window->GetID());
  ApplyPlayerCommands();
  UpdateSubtitleLift();

  ++m_frames;
  // tasks held back are posted again once they may run
  if (m_posted.WantMessage(m_frames, m_windowManager.IsNested()))
    m_windowManager.SendThreadMessage(CGUIMessage(GUI_MSG_QTUI_TASK, 0, 0));
}

CGUIWindow* CGuilibBackend::FindWindow(int windowId)
{
  if (windowId != m_windowId)
  {
    m_windowId = windowId;
    m_window = m_windowManager.GetWindow(windowId);
  }
  return m_window;
}

CGUIControl* CGuilibBackend::FindControl(int windowId, int controlId)
{
  const CGUIWindow* window = FindWindow(windowId);
  if (!window)
    return nullptr;

  Lookup& lookup = m_lookups[KeyOf(windowId, controlId)];
  const unsigned int generation = CGUIControlLookup::GetLookupGeneration();
  if (lookup.window != window || lookup.generation != generation)
  {
    lookup.window = window;
    lookup.generation = generation;
    lookup.controls = window->GetLookupControlsOf(controlId);
  }

  // as CGUIControlLookup::GetControl() chooses
  for (CGUIControl* control : lookup.controls)
  {
    if (control->IsVisible())
      return control;
  }
  return lookup.controls.empty() ? nullptr : lookup.controls.front();
}

CGUIBaseContainer* CGuilibBackend::FindContainer(int windowId, int containerId)
{
  if (windowId != m_containerWindowId || containerId != m_containerId)
  {
    m_containerWindowId = windowId;
    m_containerId = containerId;
    m_container = dynamic_cast<CGUIBaseContainer*>(FindControl(windowId, containerId));
  }
  return m_container;
}

const CGUIListItem* CGuilibBackend::FindItem(int windowId, const ItemRef& item)
{
  const CGUIBaseContainer* container = FindContainer(windowId, item.containerId);
  if (!container || item.index >= static_cast<int>(container->GetItemCount()))
    return nullptr;
  return container->GetItems()[item.index].get();
}

int CGuilibBackend::RegisterBool(int windowId, const std::string& expression)
{
  const auto [it, inserted] =
      m_boolHandles.try_emplace({windowId, expression}, static_cast<int>(m_bools.size()));
  if (inserted)
    m_bools.push_back(
        {windowId, expression,
         CServiceBroker::GetGUI()->GetInfoManager().Register(ExpandCondition(expression), windowId),
         {}});
  return it->second;
}

bool CGuilibBackend::GetBool(int handle, const ItemRef& item)
{
  if (handle < 0 || handle >= static_cast<int>(m_bools.size()))
    return false;
  Bool& entry = m_bools[handle];
  // an empty expression registers nothing
  if (!entry.info)
    return true;

  if (item.containerId == 0)
    return entry.info->Get(entry.windowId);

  if (!entry.itemInfo)
    entry.itemInfo =
        CServiceBroker::GetGUI()->GetInfoManager().Register(ExpandCondition(entry.expression), 0);
  if (item.index < 0)
    return entry.itemInfo->Get(0);
  const CGUIListItem* listItem = FindItem(entry.windowId, item);
  return listItem && entry.itemInfo->Get(0, listItem);
}

int CGuilibBackend::Register(int windowId,
                             const std::string& label,
                             const std::string& fallback,
                             bool image)
{
  std::string key;
  key.reserve(label.size() + fallback.size() + 2);
  key.append(1, image ? 'i' : 'l').append(label).append(1, '\0').append(fallback);

  const auto [it, inserted] =
      m_labelHandles.try_emplace({windowId, std::move(key)}, static_cast<int>(m_labels.size()));
  if (inserted)
    m_labels.push_back({windowId, image, label, fallback,
                        KODI::GUILIB::GUIINFO::CGUIInfoLabel(label, fallback, windowId), {}});
  return it->second;
}

int CGuilibBackend::RegisterLabel(int windowId,
                                  const std::string& label,
                                  const std::string& fallback)
{
  return Register(windowId, label, fallback, false);
}

int CGuilibBackend::RegisterImage(int windowId,
                                  const std::string& label,
                                  const std::string& fallback)
{
  return Register(windowId, label, fallback, true);
}

const KODI::GUILIB::GUIINFO::CGUIInfoLabel& CGuilibBackend::ItemLayoutInfo(Label& entry)
{
  if (!entry.itemInfo)
    entry.itemInfo.emplace(entry.label, entry.fallback, 0);
  return *entry.itemInfo;
}

const std::string& CGuilibBackend::LabelOf(int handle, const CGUIListItem* item)
{
  static const std::string empty;
  Label& entry = m_labels[handle];
  return item ? ItemLayoutInfo(entry).GetItemLabel(item, entry.image) : empty;
}

const std::string& CGuilibBackend::LabelOf(int handle, const ItemRef& item)
{
  static const std::string empty;
  if (handle < 0 || handle >= static_cast<int>(m_labels.size()))
    return empty;
  Label& entry = m_labels[handle];

  if (item.containerId == 0)
    return entry.info.GetLabel(entry.windowId, entry.image);
  if (item.index < 0)
    return ItemLayoutInfo(entry).GetLabel(0, entry.image);
  return LabelOf(handle, FindItem(entry.windowId, item));
}

std::string CGuilibBackend::GetLabel(int handle, const ItemRef& item)
{
  return LabelOf(handle, item);
}

bool CGuilibBackend::UpdateLabel(int handle,
                                 const ItemRef& item,
                                 std::string& label,
                                 uint64_t& stamp)
{
  if (handle < 0 || handle >= static_cast<int>(m_labels.size()))
    return false;

  const std::string* value;
  if (item.index < 0)
    value = &LabelOf(handle, item);
  else
  {
    // as guilib's item layouts, which update their labels when the item is invalidated
    const CGUIListItem* listItem = FindItem(m_labels[handle].windowId, item);
    const uint64_t generation = listItem ? listItem->GetInfoGeneration() : 0;
    if (generation != 0 && generation == stamp)
      return false;
    stamp = generation;
    value = &LabelOf(handle, listItem);
  }
  if (*value == label)
    return false;
  label = *value;
  return true;
}

ControlState CGuilibBackend::GetControl(int windowId, int controlId)
{
  ControlState state;
  CGUIControl* control = FindControl(windowId, controlId);
  if (!control)
    return state;
  // guilib does not process a native window's controls, so nothing else evaluates their
  // conditions
  if (m_windowManager.IsNativeQtUi(*m_window))
    control->UpdateVisibility(nullptr);

  state.exists = true;
  state.visible = control->IsVisibleLogically();
  state.focused = control->HasFocus();
  state.enabled = !control->IsDisabled();
  state.type = TypeName(control->GetControlType());
  state.x = control->GetXPosition();
  state.y = control->GetYPosition();
  state.width = control->GetWidth();
  state.height = control->GetHeight();

  switch (control->GetControlType())
  {
    case CGUIControl::GUICONTROL_LABEL:
    {
      const auto* label = static_cast<const CGUILabelControl*>(control);
      state.label = label->GetDescription();
      state.highlightStart = static_cast<int>(label->GetHighlightStart());
      state.highlightEnd = static_cast<int>(label->GetHighlightEnd());
      break;
    }
    case CGUIControl::GUICONTROL_FADELABEL:
      state.label = control->GetDescription();
      break;
    case CGUIControl::GUICONTROL_BUTTON:
    case CGUIControl::GUICONTROL_COLORBUTTON:
    case CGUIControl::GUICONTROL_RADIO:
    case CGUIControl::GUICONTROL_TOGGLEBUTTON:
    {
      auto* button = static_cast<CGUIButtonControl*>(control);
      state.selected = button->IsSelected();
      // a toggle button shows its alternative label when selected; a radio button's
      // description carries its state
      state.label = control->GetControlType() == CGUIControl::GUICONTROL_TOGGLEBUTTON
                        ? button->GetDescription()
                        : button->CGUIButtonControl::GetDescription();
      state.label2 = button->GetLabel2();
      if (control->GetControlType() == CGUIControl::GUICONTROL_COLORBUTTON)
        state.color = static_cast<CGUIColorButtonControl*>(control)->GetImageBoxColor();
      break;
    }
    case CGUIControl::GUICONTROL_EDIT:
    {
      auto* edit = static_cast<CGUIEditControl*>(control);
      state.label = edit->CGUIButtonControl::GetDescription();
      g_charsetConverter.wToUTF8(edit->GetDisplayedText(), state.label2);
      state.hint = edit->GetHint();
      if (edit->HasCursor())
      {
        state.cursor = static_cast<int>(edit->GetCursorPosition());
        state.cursorShown = edit->IsCursorShown();
      }
      break;
    }
    case CGUIControl::GUICONTROL_SPIN:
      state.label = static_cast<CGUISpinControl*>(control)->GetLabel();
      break;
    case CGUIControl::GUICONTROL_SPINEX:
    {
      auto* spin = static_cast<CGUISpinControlEx*>(control);
      state.label = spin->GetButtonLabel();
      state.label2 = spin->GetCurrentLabel();
      break;
    }
    case CGUIControl::GUICONTROL_SETTINGS_SLIDER:
    {
      auto* slider = static_cast<CGUISettingsSliderControl*>(control);
      state.label = slider->GetButtonLabel();
      state.selected = slider->IsActive();
    }
      [[fallthrough]];
    case CGUIControl::GUICONTROL_SLIDER:
    {
      auto* slider = static_cast<CGUISliderControl*>(control);
      state.label2 = slider->CGUISliderControl::GetDescription();
      state.value = 100.0f * slider->GetProportion();
      break;
    }
    case CGUIControl::GUICONTROL_PROGRESS:
      state.value = static_cast<CGUIProgressControl*>(control)->GetPercentage();
      break;
    case CGUIControl::GUICONTROL_SCROLLBAR:
    {
      // as GUIScrollBarControl::UpdateBarSize() sizes and places the bar, before its minimum size
      auto* bar = static_cast<GUIScrollBarControl*>(control);
      const int items = bar->GetNumItems();
      state.value = items > 0 ? 100.0f * std::min(bar->GetPageSize(), items) / items : 100.0f;
      state.scroll = items > 0 ? 100.0f * bar->GetOffset() / items : 0.0f;
      break;
    }
    case CGUIControl::GUICONTROL_TEXTBOX:
    {
      auto* textBox = static_cast<CGUITextBox*>(control);
      state.label = control->GetDescription();
      state.scroll = textBox->GetScrollOffset();
      state.selected = textBox->UsesMonoFont();
      break;
    }
    case CGUIControl::GUICONTROL_IMAGE:
    case CGUIControl::GUICONTROL_BORDEREDIMAGE:
    case CGUIControl::GUICONTROL_MULTI_IMAGE:
      // the image asked for, which guilib may still be loading or fading to
      state.texture = control->GetDescription();
      break;
    case CGUIControl::GUICONTROL_GROUPLIST:
      state.scroll = static_cast<CGUIControlGroupList*>(control)->GetScrollOffset();
      break;
    default:
      break;
  }
  return state;
}

WindowState CGuilibBackend::GetWindow(int windowId)
{
  WindowState state;
  const CGUIWindow* window = FindWindow(windowId);
  if (!window)
    return state;

  const CPoint position = window->GetOrigin();
  state.exists = true;
  state.x = position.x;
  state.y = position.y;
  state.width = window->GetWidth();
  state.height = window->GetHeight();
  return state;
}

ContainerState CGuilibBackend::GetContainer(int windowId, int controlId)
{
  ContainerState state;
  CGUIBaseContainer* container = FindContainer(windowId, controlId);
  if (!container)
    return state;

  state.exists = true;
  state.focused = container->HasFocus();
  state.itemCount = static_cast<int>(container->GetItemCount());
  state.offset = container->GetFirstRow();
  state.cursor = container->GetCursorSlot();
  state.scroll = container->GetScrollPosition();

  // new item objects mean new contents, whichever way the list was filled
  Container& known = m_containers[KeyOf(windowId, controlId)];
  const auto& items = container->GetItems();
  bool same = known.items.size() == items.size();
  for (size_t i = 0; same && i < items.size(); ++i)
    same = known.items[i] == items[i].get();
  if (!same)
  {
    known.items.resize(items.size());
    for (size_t i = 0; i < items.size(); ++i)
      known.items[i] = items[i].get();
    ++known.generation;
  }
  state.generation = known.generation;
  return state;
}

std::vector<ChildInfo> CGuilibBackend::GetChildren(int windowId, int groupId)
{
  std::vector<ChildInfo> children;
  CGUIControl* control = FindControl(windowId, groupId);
  if (!control || !control->IsGroup())
    return children;

  const auto& controls = static_cast<CGUIControlGroup*>(control)->GetChildren();
  children.reserve(controls.size());
  for (const CGUIControl* child : controls)
    children.push_back({child->GetID(), TypeName(child->GetControlType())});
  return children;
}

uint32_t CGuilibBackend::GetColor(const std::string& name)
{
  return CServiceBroker::GetGUI()->GetColorManager().GetColor(name);
}

bool CGuilibBackend::LoadBundled(const std::string& name, Image& image)
{
  const std::string normalized = CTextureBundleXBT::Normalize(name);

  // one reader of our own: guilib's readers seek and read a shared file on the GUI thread
  std::unique_lock lock(m_bundleMutex);
  for (Bundle& bundle : m_bundles)
  {
    if (!bundle.opened)
    {
      bundle.opened = true;
      if (!bundle.path.empty())
      {
        bundle.reader = std::make_unique<CXBTFReader>();
        if (!bundle.reader->Open(bundle.path))
          bundle.reader.reset();
      }
    }
    if (!bundle.reader)
      continue;

    CXBTFFile file;
    if (!bundle.reader->Get(normalized, file) || file.GetFrames().empty())
      continue;

    // an animation shows its first frame
    const CXBTFFrame& frame = file.GetFrames().front();
    const std::optional<std::vector<uint8_t>> data =
        CTextureBundleXBT::UnpackFrame(*bundle.reader, frame);
    if (!data)
      return false;

    KD_TEX_FMT format = frame.GetKDFormat();
    KD_TEX_SWIZ swizzle = frame.GetKDSwizzle();
    bool opaque = frame.GetKDAlpha() == KD_TEX_ALPHA_OPAQUE;
    if (!frame.GetKDFormatType())
    {
      if (frame.GetFormat() != XB_FMT_A8R8G8B8)
        return false;
      format = KD_TEX_FMT_SDR_BGRA8;
      swizzle = KD_TEX_SWIZ_RGBA;
      opaque = !frame.HasAlpha();
    }

    const size_t rows = frame.GetHeight();
    const size_t pitch = rows ? data->size() / rows : 0;
    if (!ToBgra(data->data(), pitch, frame.GetWidth(), frame.GetHeight(), format, swizzle, opaque,
                image))
    {
      CLog::Log(LOGERROR, "QtUi: texture {} has an unsupported format {:#x}", name,
                static_cast<unsigned int>(format) | static_cast<unsigned int>(swizzle));
      return false;
    }
    return true;
  }
  return false;
}

bool CGuilibBackend::LoadImage(const std::string& url, int maxWidth, int maxHeight, Image& image)
{
  if (url.empty())
    return false;

  // fitting into the size asked for, keeping the aspect ratio
  const unsigned int width = static_cast<unsigned int>(std::max(maxWidth, 0));
  const unsigned int height = static_cast<unsigned int>(std::max(maxHeight, 0));

  // the skin's own media, as CGUITextureManager::Load() finds them
  if (!CURL::IsFullPath(url))
  {
    if (LoadBundled(url, image))
      return true;
    const std::string path = CServiceBroker::GetGUI()->GetTextureManager().GetTexturePath(url);
    return !path.empty() &&
           FromTexture(CTexture::LoadFromFile(path, width, height, CAspectRatio::KEEP).get(),
                       image);
  }

  // everything else as CImageLoader::DoWork() does it
  const std::shared_ptr<CTextureCache> cache = CServiceBroker::GetTextureCache();
  if (!cache)
    return false;

  bool needsChecking = false;
  const std::string cached = cache->CheckCachedImage(url, needsChecking);
  if (!cached.empty())
  {
    const std::unique_ptr<CTexture> texture =
        CTexture::LoadFromFile(cached, width, height, CAspectRatio::KEEP);
    if (texture)
    {
      if (needsChecking)
        cache->BackgroundCacheImage(url);
      return FromTexture(texture.get(), image);
    }
  }

  std::unique_ptr<CTexture> texture;
  cache->CacheImage(url, &texture, nullptr, width, height, CAspectRatio::KEEP);
  return FromTexture(texture.get(), image);
}

// Native windows

CGuilibBackend::List* CGuilibBackend::FindList(int handle)
{
  const auto it = m_lists.find(handle);
  return it != m_lists.end() ? &it->second : nullptr;
}

int CGuilibBackend::OpenList(int windowId, const ListSpec& spec)
{
  if (spec.path.empty())
    return -1;

  // as the skin writes it for a container: <content target=... >path</content>
  TiXmlElement content("content");
  if (!spec.target.empty())
    content.SetAttribute("target", spec.target);
  if (!spec.sortBy.empty())
    content.SetAttribute("sortby", spec.sortBy);
  if (!spec.sortOrder.empty())
    content.SetAttribute("sortorder", spec.sortOrder);
  if (!spec.browse.empty())
    content.SetAttribute("browse", spec.browse);
  if (spec.limit > 0)
    content.SetAttribute("limit", spec.limit);
  content.InsertEndChild(TiXmlText(spec.path));

  // The window gives the context its labels and its items' visibility conditions are evaluated
  // in, as a container's window does; the provider needs no control.
  const int handle = m_nextList++;
  List& list = m_lists[handle];
  list.windowId = windowId;
  list.dynamic = (spec.path + spec.target + spec.sortBy + spec.sortOrder + spec.browse)
                     .find('$') != std::string::npos;
  list.content = spec.path + '\n' + spec.target + '\n' + spec.sortBy + '\n' + spec.sortOrder +
                 '\n' + spec.browse + '\n' + std::to_string(spec.limit);
  if (const auto parked = m_parked.find({windowId, list.content}); parked != m_parked.end())
  {
    list.provider = std::move(parked->second);
    list.reopened = true;
    m_parked.erase(parked);
  }
  else
    list.provider = std::make_shared<CListProvider>(&content, windowId);
  NotifyStateChanged(STATE_LISTS);
  return handle;
}

void CGuilibBackend::CloseList(int handle)
{
  const auto it = m_lists.find(handle);
  if (it == m_lists.end())
    return;
  if (it->second.control)
    --m_windowItems;
  if (const List& list = it->second; list.provider && !list.dynamic)
    m_parked[{list.windowId, list.content}] = list.provider;
  // a posted item action keeps the provider until it has run
  m_lists.erase(it);
}

void CGuilibBackend::UpdateLists(StateBatch& batch, bool dynamic)
{
  for (auto& [handle, list] : m_lists)
  {
    const bool reopened = std::exchange(list.reopened, false);
    if (!list.provider ||
        (!list.provider->TakeChanged() && !reopened && !(dynamic && list.dynamic)))
      continue;
    // as a container does every frame it is processed: starts and collects the directory jobs
    if (list.provider->Update(false) || reopened)
    {
      std::vector<std::shared_ptr<CGUIListItem>> items;
      list.provider->Fetch(items);
      if (items != list.items || list.generation == 0)
      {
        list.items = std::move(items);
        if (++list.generation == 0)
          list.generation = 1;
      }
    }
    const ListState state{list.generation, list.provider->IsUpdating()};
    if (state != list.sent)
    {
      list.sent = state;
      batch.lists.emplace_back(handle, state);
    }
  }
}

bool CGuilibBackend::ReadsPlaying(List& list, bool playing) const
{
  const bool drawn = !m_windowManager.GetWindow(list.windowId) ||
                     std::ranges::find(m_renderedWindows, list.windowId) != m_renderedWindows.end();
  if (!drawn)
  {
    list.playingUnread |= playing;
    return false;
  }
  return std::exchange(list.playingUnread, false) || playing;
}

void CGuilibBackend::UpdateRows(StateBatch& batch, bool playing)
{
  for (auto& [handle, list] : m_lists)
  {
    const bool readPlaying = ReadsPlaying(list, playing);
    for (size_t i = 0; i < list.rows.size(); ++i)
    {
      const CGUIListItem& item = *list.rows[i].item;
      if (item.GetInfoGeneration() == list.rows[i].generation &&
          (!readPlaying || IsPlaying(item, list.windowId) == list.rows[i].sent.isPlaying))
        continue;
      ReadAgain(list, handle, i, batch);
    }
    // rows read ahead are handed over as they are then
    if (list.next)
    {
      for (Row& row : *list.next)
      {
        if (row.item->GetInfoGeneration() == row.generation &&
            (!readPlaying || IsPlaying(*row.item, list.windowId) == row.sent.isPlaying))
          continue;
        row.generation = row.item->GetInfoGeneration();
        ItemRow read;
        ReadRow(*row.item, list.windowId, read);
        HoldArt(read, !ArtPending(*row.item), &row.sent);
        row.sent = std::move(read);
        list.handover.reset();
      }
    }
  }
}

bool CGuilibBackend::ReadAgain(List& list, int handle, size_t row, StateBatch& batch, bool details)
{
  const CGUIListItem& item = *list.rows[row].item;
  RowUpdate update{handle, list.rowsGeneration, static_cast<int>(row), {}};
  list.rows[row].generation = item.GetInfoGeneration();
  ReadRow(item, list.windowId, update.item);
  HoldArt(update.item, !ArtPending(item), &list.rows[row].sent);
  if (!details && update.item == list.rows[row].sent)
    return false;
  list.rows[row].sent = update.item;
  batch.rows.push_back(std::move(update));
  return true;
}

int CGuilibBackend::OpenMediaWindow(int windowId)
{
  if (!dynamic_cast<const CGUIMediaWindow*>(m_windowManager.GetWindow(windowId)))
    return -1;
  const int handle = m_nextList++;
  List& list = m_lists[handle];
  list.windowId = windowId;
  list.media = std::make_unique<CMediaWindowSource>(windowId);
  NotifyStateChanged(STATE_MEDIA_WINDOW);
  return handle;
}

void CGuilibBackend::SelectMediaItem(int handle, int row)
{
  List* list = FindList(handle);
  if (list && list->media && row >= 0 && row < static_cast<int>(list->rows.size()))
    list->media->Select(static_cast<const CFileItem*>(list->rows[row].item.get()), row);
}

void CGuilibBackend::CancelMediaLoad(int handle)
{
  if (const List* list = FindList(handle); list && list->media)
    list->media->CancelLoad();
}

void CGuilibBackend::SendMediaAction(int handle, int action, const std::string& text)
{
  // the view moves its selection, as for a key; it changes no list
  if (const List* list = FindList(handle); list && list->media)
    list->media->SendAction(action, text);
}

void CGuilibBackend::SendMediaCommand(int handle,
                                     MediaCommand command,
                                     int value,
                                     const std::string& text)
{
  // as the window's side menu would, once the press is shown
  Post(
      [this, handle, command, value, text]
      {
        if (const List* list = FindList(handle); list && list->media)
          list->media->Command(command, value, text);
      },
      true);
}

int CGuilibBackend::OpenWindowItems(int windowId, int controlId)
{
  if (controlId < 0 || !m_windowManager.GetWindow(windowId))
    return -1;
  const int handle = m_nextList++;
  List& list = m_lists[handle];
  list.windowId = windowId;
  list.control = controlId;
  ++m_windowItems;
  return handle;
}

void CGuilibBackend::ClickControl(int windowId, int controlId)
{
  Post(
      [this, windowId, controlId]
      {
        CGUIWindow* window = m_windowManager.GetWindow(windowId);
        const CGUIControl* control = window ? window->GetControl(controlId) : nullptr;
        // a disabled control does not click
        if (control && control->IsDisabled())
          return;
        CGUIMessage message(GUI_MSG_CLICKED, controlId, windowId);
        m_windowManager.SendMessage(message, windowId);
      });
}

void CGuilibBackend::DoControlAction(int windowId,
                                    int controlId,
                                    int action,
                                    const std::string& text)
{
  Post(
      [this, windowId, controlId, action, text]
      {
        CGUIWindow* window = FindWindow(windowId);
        CGUIControl* control = FindControl(windowId, controlId);
        if (!window || !control)
          return;
        if (m_windowManager.IsNativeQtUi(*window))
          control->UpdateVisibility(nullptr);
        if (control->IsDisabled() || !control->IsVisibleLogically())
          return;
        if (!control->HasFocus())
        {
          CGUIMessage focus(GUI_MSG_SETFOCUS, windowId, controlId);
          window->OnMessage(focus);
        }
        // a container clicks with an action it does not know
        if (action == ACTION_NOOP)
          return;
        // a spin steps as on its own keys: the arrow on that side, then select on it
        auto* spin = dynamic_cast<CGUISpinControl*>(control);
        if (spin && (action == ACTION_MOVE_LEFT || action == ACTION_MOVE_RIGHT))
        {
          if (spin->IsFocusedOnUp() == (action == ACTION_MOVE_LEFT))
            spin->OnAction(CAction(action));
          spin->OnAction(CAction(ACTION_SELECT_ITEM));
          return;
        }
        std::wstring unicode;
        g_charsetConverter.utf8ToW(text, unicode);
        control->OnAction(action == KEY_UNICODE && !unicode.empty() ? CAction(action, unicode[0])
                                                                    : CAction(action));
      },
      false,
      // a held key's repeats would otherwise run on after its release
      action == ACTION_MOVE_LEFT || action == ACTION_MOVE_RIGHT || action == ACTION_MOVE_UP ||
          action == ACTION_MOVE_DOWN);
}

void CGuilibBackend::UpdateWindowItems(StateBatch& batch, bool reread)
{
  for (auto& [handle, list] : m_lists)
  {
    if (!list.control)
      continue;
    std::vector<std::shared_ptr<CGUIListItem>> items;
    if (CGUIWindow* window = m_windowManager.GetWindow(list.windowId))
    {
      if (*list.control == 0)
      {
        if (std::shared_ptr<CGUIListItem> item = window->GetCurrentListItem())
          items.push_back(std::move(item));
      }
      else if (const auto* container =
                   dynamic_cast<const CGUIBaseContainer*>(window->GetControl(*list.control)))
        items = container->GetItems();
    }
    // rows of these items that changed in place, once the scene has them; the window's own item
    // is read in full, as its details (a rating set, a refresh) change in place too
    bool replaced = false;
    if (items == list.items && list.rowsGeneration == list.generation)
    {
      for (size_t i = 0; i < list.rows.size(); ++i)
      {
        // selecting an item does not change its info generation
        if (!reread && list.rows[i].item->GetInfoGeneration() == list.rows[i].generation &&
            list.rows[i].item->IsSelected() == list.rows[i].sent.isSelected)
          continue;
        // an item that became another (a set's film shown in its place) makes a new list
        ItemRow row;
        ReadRow(*list.rows[i].item, list.windowId, row);
        if (row.key != list.rows[i].sent.key)
        {
          replaced = true;
          break;
        }
        ReadAgain(list, handle, i, batch, *list.control == 0);
      }
    }
    if (items != list.items || list.generation == 0 || replaced)
    {
      list.items = std::move(items);
      if (++list.generation == 0)
        list.generation = 1;
    }
    const ListState state{list.generation, false};
    if (state != list.sent)
    {
      list.sent = state;
      batch.lists.emplace_back(handle, state);
    }
  }
}

void CGuilibBackend::PrepareLists()
{
  constexpr size_t RETIRED_PER_FRAME = 512;
  m_retired.resize(m_retired.size() - std::min(m_retired.size(), RETIRED_PER_FRAME));
  const uint32_t changes = TakeRowChanges();
  if (changes & STATE_MEDIA_WINDOW)
    UpdateMediaWindows(m_prepared);
  const bool unread = std::ranges::any_of(
      m_lists,
      [this](const auto& entry)
      {
        return entry.second.playingUnread &&
               std::ranges::find(m_renderedWindows, entry.second.windowId) !=
                   m_renderedWindows.end();
      });
  if ((changes & (STATE_ITEMS | STATE_PLAYING_ITEM)) || unread)
    UpdateRows(m_prepared, changes & STATE_PLAYING_ITEM);

  for (auto& [handle, list] : m_lists)
  {
    if (!list.next || list.handover)
      continue;
    list.handover.emplace();
    list.handover->reserve(list.next->size());
    for (const Row& row : *list.next)
      list.handover->push_back(row.sent);
  }
}

void CGuilibBackend::Retire(std::vector<Row>& rows)
{
  std::ranges::move(rows, std::back_inserter(m_retired));
  rows.clear();
}

void CGuilibBackend::ReadMediaRows(List& list, int handle, StateBatch& batch)
{
  const std::vector<Row>& before = list.next ? *list.next : list.rows;
  std::unordered_map<std::string_view, const ItemRow*> had;
  std::vector<Row> rows;
  rows.reserve(list.items.size());
  for (const auto& item : list.items)
  {
    Row& row = rows.emplace_back(Row{item, item->GetInfoGeneration(), {}});
    ReadRow(*item, list.windowId, row.sent);
    if (!ArtPending(*item))
      continue;
    if (had.empty())
    {
      for (const Row& old : before)
        had.emplace(old.sent.key, &old.sent);
    }
    const auto it = had.find(row.sent.key);
    HoldArt(row.sent, false, it != had.end() ? it->second : nullptr);
  }

  // The same items listed again, as after playback, stay the list the scene has: it is sent
  // the rows that changed. Rows not yet handed over are replaced.
  const auto sent = [](const Row& row) -> const ItemRow& { return row.sent; };
  if (list.generation != 0)
  {
    if (list.next)
    {
      if (ChangedRows(*list.next, rows, sent))
      {
        list.next = std::move(rows);
        list.handover.reset();
        return;
      }
    }
    else if (list.rowsGeneration == list.generation)
    {
      // past a quarter of the rows, the list fetched again reaches the scene sooner
      if (const auto changed = ChangedRows(list.rows, rows, sent);
          changed && changed->size() <= rows.size() / 4)
      {
        for (const size_t i : *changed)
          batch.rows.push_back({handle, list.rowsGeneration, static_cast<int>(i), rows[i].sent});
        Retire(list.rows);
        list.rows = std::move(rows);
        return;
      }
    }
  }
  list.next = std::move(rows);
  list.handover.reset();
  if (++list.generation == 0)
    list.generation = 1;
}

void CGuilibBackend::UpdateMediaWindows(StateBatch& batch)
{
  for (auto& [handle, list] : m_lists)
  {
    if (!list.media)
      continue;
    MediaWindowState state;
    std::vector<std::shared_ptr<CFileItem>> items;
    bool bound;
    if (!list.media->Take(state, items, bound))
      continue;
    if (bound)
    {
      std::vector<std::shared_ptr<CGUIListItem>> next(items.begin(), items.end());
      if (next != list.items || list.generation == 0)
      {
        list.items = std::move(next);
        ReadMediaRows(list, handle, batch);
      }
    }
    state.list = {list.generation, false};
    list.sent = state.list;
    if (state == list.mediaSent)
      continue;
    list.mediaSent = state;
    batch.mediaWindows.emplace_back(handle, std::move(state));
  }
}

std::vector<ItemRow> CGuilibBackend::GetListItems(int handle)
{
  std::vector<ItemRow> items;
  List* list = FindList(handle);
  if (!list)
    return items;

  // a media window's rows were read before the scene's update
  if (list->media)
  {
    if (list->next)
    {
      Retire(list->rows);
      list->rows = std::move(*list->next);
      list->next.reset();
      list->rowsGeneration = list->generation;
      if (list->handover)
      {
        items = std::move(*list->handover);
        list->handover.reset();
        return items;
      }
    }
    items.reserve(list->rows.size());
    for (const Row& row : list->rows)
      items.push_back(row.sent);
    return items;
  }

  list->rows.clear();
  list->rows.reserve(list->items.size());
  list->rowsGeneration = list->sent.generation;
  items.reserve(list->items.size());
  for (const auto& item : list->items)
  {
    Row& row = list->rows.emplace_back(Row{item, item->GetInfoGeneration(), {}});
    ReadRow(*item, list->windowId, row.sent);
    items.push_back(row.sent);
  }
  return items;
}

bool CGuilibBackend::GetListItem(int handle, int row, ItemData& item)
{
  List* list = FindList(handle);
  if (!list || row < 0 || row >= static_cast<int>(list->rows.size()))
    return false;
  ReadItem(*list->rows[row].item, list->windowId, item);
  return true;
}

std::string CGuilibBackend::GetListItemLabel(int handle, int row, const std::string& label)
{
  List* list = FindList(handle);
  if (!list || row < 0 || row >= static_cast<int>(list->rows.size()))
    return {};

  const std::string text = label.find('$') == std::string::npos ? "$INFO[" + label + "]" : label;
  auto it = m_itemLabels.find({list->windowId, text});
  if (it == m_itemLabels.end())
    it = m_itemLabels
             .try_emplace({list->windowId, text}, text, std::string(), list->windowId)
             .first;
  return it->second.GetItemLabel(list->rows[row].item.get());
}

bool CGuilibBackend::DoListItemAction(int handle, int row, int action)
{
  List* list = FindList(handle);
  if (!list || row < 0 || row >= static_cast<int>(list->rows.size()))
    return false;

  if (list->control)
  {
    if (*list->control == 0)
      return false;
    // as the container would, on the row; a row that moved by then is not acted on
    Post(
        [this, windowId = list->windowId, control = *list->control, row, action,
         item = list->rows[row].item]
        {
          CGUIWindow* window = m_windowManager.GetWindow(windowId);
          auto* container =
              window ? dynamic_cast<CGUIBaseContainer*>(window->GetControl(control)) : nullptr;
          if (!container || row >= static_cast<int>(container->GetItems().size()) ||
              container->GetItems()[row] != item)
            return;
          CGUIMessage select(GUI_MSG_ITEM_SELECT, windowId, control, row);
          container->OnMessage(select);
          if (action != ACTION_NOOP)
            container->OnAction(CAction(action));
        });
    return true;
  }

  if (list->media)
  {
    // as the window's view would; a row of another list by then is no longer found
    Post(
        [this, handle, row, action, item = list->rows[row].item]
        {
          if (const List* list = FindList(handle); list && list->media)
            list->media->Act(static_cast<const CFileItem*>(item.get()), row, action);
        },
        true);
    return true;
  }

  // a channel switches as from Kodi's channel dialogs: unlike the provider's play, this
  // leaves full-screen video as it is, so the channel's information stays up after it
  if (action == ACTION_PLAYER_PLAY)
  {
    auto item = std::static_pointer_cast<CFileItem>(list->rows[row].item);
    if (item->HasPVRChannelInfoTag())
    {
      Post([item] { CServiceBroker::GetPVRManager().Get<PVR::GUI::Playback>().SwitchToChannel(*item); });
      return true;
    }
  }

  // what a container does with its provider for these actions
  bool (CListProvider::*method)(const std::shared_ptr<CGUIListItem>&);
  switch (action)
  {
    case ACTION_SELECT_ITEM:
      method = &CListProvider::OnClick;
      break;
    case ACTION_PLAYER_PLAY:
      method = &CListProvider::OnPlay;
      break;
    case ACTION_SHOW_INFO:
      method = &CListProvider::OnInfo;
      break;
    case ACTION_CONTEXT_MENU:
      method = &CListProvider::OnContextMenu;
      break;
    default:
      return false;
  }
  Post([provider = list->provider, item = list->rows[row].item, method]
       { ((*provider).*method)(item); });
  return true;
}

int CGuilibBackend::TranslateAction(const std::string& name)
{
  unsigned int id = 0;
  return KODI::ACTION::CActionTranslator::TranslateString(name, id) ? static_cast<int>(id) : 0;
}

int CGuilibBackend::RequestItemDetails(const std::string& mediaType, int dbId)
{
  if (dbId < 0 || (mediaType != MediaTypeMovie && mediaType != MediaTypeEpisode &&
                   mediaType != MediaTypeTvShow && mediaType != MediaTypeMusicVideo))
    return 0;
  const int request = ++m_lastRequest;
  CServiceBroker::GetJobManager()->Submit(
      [details = m_details, request, mediaType, dbId]
      {
        ItemDetails read = ReadDetails(mediaType, dbId);
        {
          std::lock_guard lock(details->mutex);
          details->answers.emplace_back(request, std::move(read));
        }
        NotifyStateChanged(STATE_ITEMS);
      });
  return request;
}

int CGuilibBackend::OpenTv(bool radio)
{
  const int handle = m_nextList++;
  m_tvs[handle] = std::make_unique<CTvSource>(radio);
  NotifyStateChanged(STATE_TV);
  return handle;
}

void CGuilibBackend::CloseTv(int handle)
{
  m_tvs.erase(handle);
}

void CGuilibBackend::SetTvGroup(int handle, int groupId)
{
  if (const auto it = m_tvs.find(handle); it != m_tvs.end())
    it->second->SetGroup(groupId);
}

void CGuilibBackend::WantTvGuide(int handle,
                                 const std::vector<int64_t>& channels,
                                 int64_t from,
                                 int64_t to)
{
  if (const auto it = m_tvs.find(handle); it != m_tvs.end())
    it->second->Want(channels, from, to);
}

void CGuilibBackend::ActOnTv(int handle, int64_t channel, unsigned int programme, TvAction action)
{
  // as a click; a source closed by then does nothing
  Post(
      [this, handle, channel, programme, action]
      {
        if (const auto it = m_tvs.find(handle); it != m_tvs.end())
          it->second->Act(channel, programme, action);
      },
      true);
}

bool CGuilibBackend::ExecuteBuiltin(int windowId, const std::string& builtin)
{
  if (builtin.empty())
    return false;
  // as a skin's <onclick> runs it, in order with the tasks posted around it
  CGUIMessage message(GUI_MSG_EXECUTE, 0, windowId);
  message.SetStringParam(builtin);
  Post([this, message] { m_windowManager.SendThreadMessage(message); });
  return true;
}

std::string CGuilibBackend::ExpandCondition(const std::string& condition)
{
  const auto skin = CServiceBroker::GetGUI()->GetSkinInfo();
  if (condition.find("$EXP[") == std::string::npos || !skin)
    return condition;
  // as the skin's includes resolve a <visible> condition
  TiXmlElement visible("visible");
  visible.InsertEndChild(TiXmlText(condition));
  skin->ResolveIncludes(&visible);
  const TiXmlNode* text = visible.FirstChild();
  return text ? text->ValueStr() : condition;
}

bool CGuilibBackend::SetSetting(const std::string& id, const std::string& value)
{
  const auto settings = CServiceBroker::GetSettingsComponent();
  if (!settings || !settings->GetSettings()->GetSetting(id))
    return false;
  // its callbacks may ask the user
  Post(
      [id, value]
      {
        if (const auto setting = CServiceBroker::GetSettingsComponent()->GetSettings()->GetSetting(id))
          setting->FromString(value);
      });
  return true;
}

std::string CGuilibBackend::Localize(int id)
{
  // skin strings are the skin add-on's
  return CGUIUtils::GetLocalizedString(static_cast<uint32_t>(id));
}

std::vector<std::pair<int, std::string>> CGuilibBackend::GetStrings()
{
  // as CGUIUtils::GetLocalizedString() answers: the skin's range from the skin's own strings
  const auto& strings = CServiceBroker::GetResourcesComponent().GetLocalizeStrings();
  std::vector<std::pair<int, std::string>> all;
  for (auto& [code, string] : strings.GetAll())
    if (!ADDON::IsSkinStringId(code))
      all.emplace_back(static_cast<int>(code), std::move(string));
  const auto gui = CServiceBroker::GetGUI();
  const auto skin = gui ? gui->GetSkinInfo() : nullptr;
  if (skin)
    for (auto& [code, string] : strings.GetAllAddonStrings(skin->ID()))
      if (ADDON::IsSkinStringId(code))
        all.emplace_back(static_cast<int>(code), std::move(string));
  return all;
}

void CGuilibBackend::SubscribeState(uint32_t domains)
{
  m_state->Subscribe(domains);
}

StateValue CGuilibBackend::WatchState(const StateKey& key)
{
  return m_state->Watch(key);
}

void CGuilibBackend::SendPlayerCommand(const PlayerCommand& command)
{
  std::lock_guard lock(m_commandMutex);
  m_commands.push_back(command);
}

void CGuilibBackend::SetVideoArea(int windowId, float x, float y, float width, float height)
{
  std::lock_guard lock(m_videoAreaMutex);
  if (width > 0 && height > 0)
    m_videoAreas[windowId] = CRect(x, y, x + width, y + height);
  else
    m_videoAreas.erase(windowId);
}

CRect CGuilibBackend::GetVideoArea(int windowId) const
{
  std::lock_guard lock(m_videoAreaMutex);
  const auto it = m_videoAreas.find(windowId);
  return it != m_videoAreas.end() ? it->second : CRect();
}

void CGuilibBackend::ApplyPlayerCommands()
{
  std::vector<PlayerCommand> commands;
  {
    std::lock_guard lock(m_commandMutex);
    commands.swap(m_commands);
  }
  if (commands.empty())
    return;

  const auto player = CServiceBroker::GetAppComponents().GetComponent<CApplicationPlayer>();
  // as the OSD's buttons run them, in the message pump: stopping or changing the item closes
  // windows, which must not happen while guilib processes them
  const auto builtin = [this](const char* name)
  {
    CGUIMessage message(GUI_MSG_EXECUTE, 0, 0);
    message.SetStringParam(name);
    m_windowManager.SendThreadMessage(message);
  };
  for (const PlayerCommand& command : commands)
  {
    const bool playing = player->IsPlaying();
    switch (command.kind)
    {
      case PlayerCommandKind::PlayPause:
        builtin("PlayerControl(Play)");
        break;
      case PlayerCommandKind::Stop:
        builtin("PlayerControl(Stop)");
        break;
      case PlayerCommandKind::Next:
        builtin("PlayerControl(Next)");
        break;
      case PlayerCommandKind::Previous:
        builtin("PlayerControl(Previous)");
        break;
      case PlayerCommandKind::SeekTo:
        if (playing && player->CanSeek())
          player->SeekTime(command.value);
        break;
      case PlayerCommandKind::SeekBy:
        if (playing && player->CanSeek())
          player->SeekTimeRelative(command.value);
        break;
      case PlayerCommandKind::Chapter:
        // chapters count from 1 in the player
        if (playing && command.value >= 0 && command.value < player->GetChapterCount())
          player->SeekChapter(static_cast<int>(command.value) + 1);
        break;
      case PlayerCommandKind::AudioStream:
        if (playing && command.value >= 0 && command.value < player->GetAudioStreamCount())
          player->SetAudioStream(static_cast<int>(command.value));
        break;
      case PlayerCommandKind::Subtitle:
        if (!playing)
          break;
        if (command.value < 0)
          player->SetSubtitleVisible(false);
        else if (command.value < player->GetSubtitleCount())
        {
          player->SetSubtitle(static_cast<int>(command.value));
          player->SetSubtitleVisible(true);
        }
        break;
      case PlayerCommandKind::Speed:
        if (playing)
          player->SetPlaySpeed(command.speed);
        break;
      case PlayerCommandKind::SubtitleLimit:
        m_subtitleLimit = static_cast<int>(command.value);
        break;
    }
  }
  m_state->CommandApplied(commands.back().id);
}

void CGuilibBackend::UpdateSubtitleLift()
{
  if (m_subtitleLimit < 0 && !m_subtitleLift.Lifted())
    return;

  const auto player = CServiceBroker::GetAppComponents().GetComponent<CApplicationPlayer>();
  const auto settings = CServiceBroker::GetSettingsComponent()->GetSubtitlesSettings();
  const SUBTITLES::Align align = settings->GetAlignment();
  const RESOLUTION_INFO resInfo = CServiceBroker::GetWinSystem()->GetGfxContext().GetResInfo();

  CSubtitleLift::Frame frame;
  if (m_subtitleLimit >= 0)
  {
    // the player's position is where the text's bottom is, less the vertical margin
    const int margin = static_cast<int>(static_cast<float>(resInfo.iHeight) / 100 *
                                        settings->GetVerticalMarginPerc());
    frame.limit = m_subtitleLimit * resInfo.iHeight / 1080 - margin;
  }
  frame.panelUp = m_windowManager.IsWindowActive(WINDOW_DIALOG_VIDEO_OSD) ||
                  m_windowManager.IsWindowActive(WINDOW_DIALOG_SEEK_BAR);
  frame.calibrating = m_windowManager.IsWindowActive(WINDOW_SCREEN_CALIBRATION);
  frame.playing = player->IsPlayingVideo();
  // the other alignments place subtitles themselves
  frame.movable = frame.playing && player->GetSubtitleVisible() &&
                  (align == SUBTITLES::Align::MANUAL || align == SUBTITLES::Align::BOTTOM_OUTSIDE);
  frame.position = player->GetVideoSettings().m_subtitleVerticalPosition;
  if (const std::optional<int> position = m_subtitleLift.Update(frame))
    player->SetSubtitleVerticalPosition(*position, false);
}

void CGuilibBackend::SetSubtitles(SubtitleState subtitles)
{
  if (subtitles == m_subtitles)
    return;
  m_subtitles = std::move(subtitles);
  m_subtitlesChanged = true;
}

bool CGuilibBackend::TakeStateChanges(StateBatch& batch)
{
  m_state->Take(batch);
  if (m_subtitlesChanged)
  {
    batch.subtitles = m_subtitles;
    batch.changed |= STATE_SUBTITLES;
    m_subtitlesChanged = false;
  }

  // Lists whose path, sort or limit are info labels have no event: they are looked at once a
  // second.
  const unsigned int now = m_state->FrameTime();
  const bool dynamic = static_cast<int>(now - m_listsDue) >= 0;
  if (dynamic)
    m_listsDue = now + 1000;
  if ((batch.changed & STATE_LISTS) || dynamic)
    UpdateLists(batch, dynamic);
  // read by PrepareLists(): only moved here
  std::ranges::move(m_prepared.mediaWindows, std::back_inserter(batch.mediaWindows));
  std::ranges::move(m_prepared.rows, std::back_inserter(batch.rows));
  m_prepared.mediaWindows.clear();
  m_prepared.rows.clear();
  for (const auto& [handle, source] : m_tvs)
    source->Take(handle, batch, now);
  if (m_windowItems > 0)
    UpdateWindowItems(batch, batch.changed & STATE_ITEMS);
  {
    std::lock_guard lock(m_details->mutex);
    batch.details = std::move(m_details->answers);
    m_details->answers.clear();
  }
  batch.changed &= ~(STATE_LISTS | STATE_ITEMS | STATE_MEDIA_WINDOW | STATE_TV);
  if (!batch.lists.empty())
    batch.changed |= STATE_LISTS;
  if (!batch.mediaWindows.empty())
    batch.changed |= STATE_MEDIA_WINDOW;
  if (!batch.rows.empty() || !batch.details.empty())
    batch.changed |= STATE_ITEMS;
  if (!batch.tv.empty() || !batch.guides.empty())
    batch.changed |= STATE_TV;
  return batch.changed != 0;
}

void CGuilibBackend::Post(std::function<void()> task, bool window, bool now)
{
  // the frame drawn next shows the press; it is presented before the frame after it begins
  m_posted.Post(std::move(task), now ? m_frames : m_frames + 2, window, now);
  m_windowManager.SendThreadMessage(CGUIMessage(GUI_MSG_QTUI_TASK, 0, 0));
}

void CGuilibBackend::RunMoves()
{
  m_posted.RunMoves(m_frames, m_windowManager.IsNested());
}

bool CGuilibBackend::OnMessage(CGUIMessage& message)
{
  m_state->OnMessage(message);
  if (message.GetMessage() != GUI_MSG_QTUI_TASK)
    return false;
  m_posted.Next(m_frames, m_windowManager.IsNested());
  return true;
}
