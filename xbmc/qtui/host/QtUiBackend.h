/*
 *  Copyright (C) 2026 Team Kodi
 *  This file is part of Kodi - https://kodi.tv
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *  See LICENSES/README.md for more information.
 */

#pragma once

#include <cstdint>
#include <string>
#include <utility>
#include <vector>

namespace KODI::QTUI
{

/*!
 * \brief An item of a container, for labels and conditions used inside item layouts.
 *
 * index is the position in the container's item list; a negative index means
 * no item, and the label or condition is evaluated for the window alone.
 */
struct ItemRef
{
  int containerId{0};
  int index{-1};
};

struct ControlState
{
  bool exists{false};
  bool visible{false};
  bool focused{false};
  bool enabled{true};
  bool selected{false}; //!< radio button, toggle button, or a button drawn as selected
  std::string type; //!< as in the skin: "button", "label", "grouplist", ...
  std::string label;
  std::string label2;
  std::string texture; //!< image and multi image controls: the file shown
  //! progress and slider: percent; scroll bar: the part of the list a page shows, percent
  float value{0.0f};
  //! group list and text box: offset in skin pixels; scroll bar: first item shown, percent
  float scroll{0.0f};
  //! Position in the parent group and size, in skin pixels, as guilib has them now.
  float x{0.0f};
  float y{0.0f};
  float width{0.0f};
  float height{0.0f};
  int cursor{-1}; //!< edit: cursor position in label2, in characters; -1 if guilib draws none
  bool cursorShown{false}; //!< edit: the blinking cursor is in its shown phase
  std::string hint; //!< edit: shown in place of an empty label2 while not focused

  bool operator==(const ControlState&) const = default;
};

struct WindowState
{
  bool exists{false};
  //! Position of the window's controls, origins applied, and size, in skin pixels.
  float x{0.0f};
  float y{0.0f};
  float width{0.0f};
  float height{0.0f};

  bool operator==(const WindowState&) const = default;
};

struct ContainerState
{
  bool exists{false};
  bool focused{false};
  int itemCount{0};
  int offset{0}; //!< first row or column shown, as guilib counts it
  int cursor{0}; //!< focused slot, relative to offset
  float scroll{0.0f}; //!< scroll position in skin pixels
  uint32_t generation{0}; //!< changes whenever the list of items does

  bool operator==(const ContainerState&) const = default;
};

struct ChildInfo
{
  int id{0};
  std::string type;

  bool operator==(const ChildInfo&) const = default;
};

struct Image
{
  int width{0};
  int height{0};
  std::vector<uint8_t> bgra; //!< straight alpha, rows top first
};

//! A directory shown by a native window, as a container's <content> element gives it.
struct ListSpec
{
  std::string path; //!< videodb://, library://, addons://, favourites://, a playlist, a folder ...
  std::string target; //!< window that opens folders, e.g. "videos"; empty: the path's own
  std::string sortBy; //!< as <content sortby>: "title", "random", "lastplayed", ...
  std::string sortOrder; //!< "ascending" or "descending"
  std::string browse; //!< as <content browse>: "auto", "always", "never"
  int limit{0}; //!< 0: no limit

  bool operator==(const ListSpec&) const = default;
};

struct ListState
{
  uint32_t generation{0}; //!< 0 until the first fetch is done, then changes with the items
  bool updating{false};

  bool operator==(const ListState&) const = default;
};

//! A snapshot of one item of a list; fields that do not apply are empty or zero.
struct ListItem
{
  std::string label;
  std::string label2;
  std::string path;
  bool isFolder{false};
  std::string mediaType; //!< ListItem.DBType: movie, tvshow, season, episode, album, ...
  std::string title;
  std::string showTitle;
  std::string plot;
  int year{0};
  float rating{0.0f};
  int duration{0}; //!< seconds
  int playCount{0};
  float resumePercent{0.0f};
  int season{-1};
  int episode{-1};
  //! art type -> image URL as LoadImage() takes it: poster, fanart, thumb, icon, landscape, ...
  std::vector<std::pair<std::string, std::string>> art;

  bool operator==(const ListItem&) const = default;
};

enum class ItemAction
{
  Activate, //!< what a click does: play, open or browse
  Play,
  Info,
  ContextMenu,
};

/*!
 * \brief What the Qt Quick scene asks of the application it draws for.
 *
 * Everything is called on the thread that calls CQtUiHost::Frame(), except
 * LoadImage(), which is called on worker threads.
 */
class IBackend
{
public:
  virtual ~IBackend() = default;

  //! \return a handle for GetBool(); the same expression and window give the same handle
  virtual int RegisterBool(int windowId, const std::string& expression) = 0;
  virtual bool GetBool(int handle, const ItemRef& item) = 0;

  //! \param label a skin label, with $INFO, $VAR, $LOCALIZE and the like unresolved
  virtual int RegisterLabel(int windowId,
                            const std::string& label,
                            const std::string& fallback) = 0;
  /*!
   * \brief As RegisterLabel(), for a label naming an image (a texture's source):
   * GetLabel() then resolves it as guilib does for image controls, preferring
   * art and icons.
   */
  virtual int RegisterImage(int windowId, const std::string& label, const std::string& fallback)
  {
    return RegisterLabel(windowId, label, fallback);
  }
  virtual std::string GetLabel(int handle, const ItemRef& item) = 0;
  /*!
   * \brief As GetLabel(), into \p label.
   * \param stamp kept with \p label, 0 at first: lets the backend skip the work while the label
   * cannot have changed, as for an item whose information is unchanged
   * \return true if \p label changed
   */
  virtual bool UpdateLabel(int handle, const ItemRef& item, std::string& label, uint64_t& stamp)
  {
    std::string value = GetLabel(handle, item);
    if (value == label)
      return false;
    label = std::move(value);
    return true;
  }

  virtual ControlState GetControl(int windowId, int controlId) = 0;
  virtual WindowState GetWindow(int windowId) { return {}; }
  virtual ContainerState GetContainer(int windowId, int controlId) = 0;

  //! The controls directly inside a group, for groups filled at run time.
  virtual std::vector<ChildInfo> GetChildren(int windowId, int groupId) = 0;

  //! \return ARGB, or 0 if the skin has no colour of that name
  virtual uint32_t GetColor(const std::string& name) = 0;

  /*!
   * \brief Load a texture as the skin names it: a file of the skin's media, a
   * special:// or image:// URL, or a path.
   * \param maxWidth,maxHeight the largest size wanted; 0 for the texture's own
   */
  virtual bool LoadImage(const std::string& url, int maxWidth, int maxHeight, Image& image) = 0;

  // Native windows. Lists are fetched asynchronously; a list's rows are the
  // items its last GetListItems() returned.

  //! \return a handle, or -1 if the list cannot be shown
  virtual int OpenList(int windowId, const ListSpec& spec) { return -1; }
  virtual void CloseList(int handle) {}
  //! Asked once per frame for every open list.
  virtual ListState GetListState(int handle) { return {}; }
  virtual std::vector<ListItem> GetListItems(int handle) { return {}; }
  //! \param label an info label for the row's item: "ListItem.Studio" or "$INFO[ListItem.Studio]"
  virtual std::string GetListItemLabel(int handle, int row, const std::string& label)
  {
    return {};
  }
  virtual bool DoListItemAction(int handle, int row, ItemAction action) { return false; }

  //! Run a built-in such as "ActivateWindow(Videos,videodb://movies/titles/,return)".
  virtual bool ExecuteBuiltin(int windowId, const std::string& builtin) { return false; }
  virtual std::string Localize(int id) { return {}; }
};

} // namespace KODI::QTUI
