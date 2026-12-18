/*
 *  Copyright (C) 2026 Team Kodi
 *  This file is part of Kodi - https://kodi.tv
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *  See LICENSES/README.md for more information.
 */

#include "GuilibBackend.h"

#include "GUIInfoManager.h"
#include "ServiceBroker.h"
#include "TextureCache.h"
#include "URL.h"
#include "filesystem/SpecialProtocol.h"
#include "guilib/GUIBaseContainer.h"
#include "guilib/GUIButtonControl.h"
#include "guilib/GUIColorManager.h"
#include "guilib/GUIComponent.h"
#include "guilib/GUIControlFactory.h"
#include "guilib/GUIControlGroup.h"
#include "guilib/GUIControlGroupList.h"
#include "guilib/GUIEditControl.h"
#include "guilib/GUIListItem.h"
#include "guilib/GUIProgressControl.h"
#include "guilib/GUIScrollBarControl.h"
#include "guilib/GUISettingsSliderControl.h"
#include "guilib/GUISliderControl.h"
#include "guilib/GUISpinControl.h"
#include "guilib/GUISpinControlEx.h"
#include "guilib/GUITextBox.h"
#include "guilib/GUIToggleButtonControl.h"
#include "guilib/GUIWindow.h"
#include "guilib/GUIWindowManager.h"
#include "guilib/Texture.h"
#include "guilib/TextureBundleXBT.h"
#include "guilib/TextureFormats.h"
#include "guilib/TextureManager.h"
#include "guilib/XBTF.h"
#include "guilib/XBTFReader.h"
#include "settings/Settings.h"
#include "settings/SettingsComponent.h"
#include "utils/CharsetConverter.h"
#include "utils/StringUtils.h"
#include "utils/URIUtils.h"
#include "utils/log.h"
#include "windowing/GraphicContext.h"
#include "windowing/WinSystem.h"

#include <algorithm>
#include <array>
#include <cstring>
#include <optional>

using namespace KODI::QTUI;

namespace
{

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

} // namespace

CGuilibBackend::CGuilibBackend(CGUIWindowManager& windowManager) : m_windowManager(windowManager)
{
}

CGuilibBackend::~CGuilibBackend() = default;

void CGuilibBackend::LoadSkin()
{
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
}

void CGuilibBackend::UnloadSkin()
{
  m_bools.clear();
  m_boolHandles.clear();
  m_labels.clear();
  m_labelHandles.clear();
  m_containers.clear();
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

CGUIWindow* CGuilibBackend::FindWindow(int windowId)
{
  if (windowId != m_windowId)
  {
    m_windowId = windowId;
    m_window = m_windowManager.GetWindow(windowId);
  }
  return m_window;
}

CGUIBaseContainer* CGuilibBackend::FindContainer(int windowId, int containerId)
{
  if (windowId != m_containerWindowId || containerId != m_containerId)
  {
    m_containerWindowId = windowId;
    m_containerId = containerId;
    m_container = nullptr;
    if (CGUIWindow* window = FindWindow(windowId))
      m_container = dynamic_cast<CGUIBaseContainer*>(window->GetControl(containerId));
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
    m_bools.push_back({windowId, CServiceBroker::GetGUI()->GetInfoManager().Register(
                                     expression, windowId)});
  return it->second;
}

bool CGuilibBackend::GetBool(int handle, const ItemRef& item)
{
  if (handle < 0 || handle >= static_cast<int>(m_bools.size()))
    return false;
  const Bool& entry = m_bools[handle];
  // an empty expression registers nothing
  if (!entry.info)
    return true;

  if (item.index < 0)
    return entry.info->Get(entry.windowId);

  const CGUIListItem* listItem = FindItem(entry.windowId, item);
  return listItem && entry.info->Get(entry.windowId, listItem);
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
    m_labels.push_back(
        {windowId, image, KODI::GUILIB::GUIINFO::CGUIInfoLabel(label, fallback, windowId)});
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

std::string CGuilibBackend::GetLabel(int handle, const ItemRef& item)
{
  if (handle < 0 || handle >= static_cast<int>(m_labels.size()))
    return {};
  const Label& entry = m_labels[handle];

  if (item.index < 0)
    return entry.info.GetLabel(entry.windowId, entry.image);

  const CGUIListItem* listItem = FindItem(entry.windowId, item);
  return listItem ? entry.info.GetItemLabel(listItem, entry.image) : std::string();
}

ControlState CGuilibBackend::GetControl(int windowId, int controlId)
{
  ControlState state;
  CGUIWindow* window = FindWindow(windowId);
  CGUIControl* control = window ? window->GetControl(controlId) : nullptr;
  if (!control)
    return state;

  state.exists = true;
  state.visible = control->IsVisibleLogically();
  state.focused = control->HasFocus();
  state.enabled = !control->IsDisabled();
  state.type = TypeName(control->GetControlType());

  switch (control->GetControlType())
  {
    case CGUIControl::GUICONTROL_LABEL:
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
      break;
    }
    case CGUIControl::GUICONTROL_EDIT:
    {
      auto* edit = static_cast<CGUIEditControl*>(control);
      state.label = edit->CGUIButtonControl::GetDescription();
      g_charsetConverter.wToUTF8(edit->GetDisplayedText(), state.label2);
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
      state.label = static_cast<CGUISettingsSliderControl*>(control)->GetButtonLabel();
      [[fallthrough]];
    case CGUIControl::GUICONTROL_SLIDER:
    {
      auto* slider = static_cast<CGUISliderControl*>(control);
      state.label2 = slider->CGUISliderControl::GetDescription();
      state.value = slider->GetPercentage();
      break;
    }
    case CGUIControl::GUICONTROL_PROGRESS:
      state.value = static_cast<CGUIProgressControl*>(control)->GetPercentage();
      break;
    case CGUIControl::GUICONTROL_SCROLLBAR:
      state.value = static_cast<GUIScrollBarControl*>(control)->GetPercentage();
      break;
    case CGUIControl::GUICONTROL_TEXTBOX:
      state.label = control->GetDescription();
      state.scroll = static_cast<CGUITextBox*>(control)->GetScrollOffset();
      break;
    case CGUIControl::GUICONTROL_IMAGE:
    case CGUIControl::GUICONTROL_BORDEREDIMAGE:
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
  Container& known =
      m_containers[(static_cast<uint64_t>(static_cast<uint32_t>(windowId)) << 32) |
                   static_cast<uint32_t>(controlId)];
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
  CGUIWindow* window = FindWindow(windowId);
  CGUIControl* control = window ? window->GetControl(groupId) : nullptr;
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
