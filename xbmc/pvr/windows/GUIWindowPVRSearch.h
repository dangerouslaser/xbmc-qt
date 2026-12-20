/*
 *  Copyright (C) 2012-2018 Team Kodi
 *  This file is part of Kodi - https://kodi.tv
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *  See LICENSES/README.md for more information.
 */

#pragma once

#include "dialogs/GUIDialogContextMenu.h"
#include "pvr/dialogs/GUIDialogPVRGuideSearch.h"
#include "pvr/windows/GUIWindowPVRBase.h"

#include <functional>
#include <memory>
#include <string>

class CFileItem;

namespace PVR
{
class CPVREpgSearchFilter;

class CGUIWindowPVRSearchBase : public CGUIWindowPVRBase
{
public:
  CGUIWindowPVRSearchBase(bool bRadio, int id, const std::string& xmlFile);
  ~CGUIWindowPVRSearchBase() override;

  bool OnAction(const CAction& action) override;
  bool OnMessage(CGUIMessage& message) override;
  void GetContextButtons(int itemNumber, CContextButtons& buttons) override;
  bool OnContextButton(int itemNumber, CONTEXT_BUTTON button) override;
  bool Update(const std::string& strDirectory, bool updateFilterPath = true) override;
  void UpdateButtons() override;

  /*!
   * @brief set the item to search similar events for.
   * @param item the epg event to search similar events for.
   */
  void SetItemToSearch(const CFileItem& item);

  /*!
   * @brief Open the search dialog for the given search filter item.
   * @param item the epg search filter.
   * @return The result of the dialog
   */
  CGUIDialogPVRGuideSearch::Result OpenDialogSearch(const CFileItem& item);

  /*!
   * @brief The search the window shows.
   * @return The search filter, or nullptr if there was no search yet.
   */
  std::shared_ptr<const CPVREpgSearchFilter> GetSearchFilter() const { return m_searchfilter; }

  /*!
   * @brief Search again, with the search shown (or a new one) changed, as the search dialog's
   * Search button does.
   * @param change what to change in a copy of the search filter.
   */
  void Search(const std::function<void(CPVREpgSearchFilter&)>& change);

protected:
  void OnPrepareFileItems(CFileItemList& items) override;

private:
  bool OnContextButtonClear(CONTEXT_BUTTON button);

  CGUIDialogPVRGuideSearch::Result OpenDialogSearch(
      const std::shared_ptr<CPVREpgSearchFilter>& searchFilter);

  void ExecuteSearch();

  void SetSearchFilter(const std::shared_ptr<CPVREpgSearchFilter>& searchFilter);

  bool m_bSearchConfirmed = false;
  std::shared_ptr<CPVREpgSearchFilter> m_searchfilter;
};

class CGUIWindowPVRTVSearch : public CGUIWindowPVRSearchBase
{
public:
  CGUIWindowPVRTVSearch() : CGUIWindowPVRSearchBase(false, WINDOW_TV_SEARCH, "MyPVRSearch.xml") {}

protected:
  std::string GetRootPath() override;
  std::string GetStartFolder(const std::string& dir) override;
  std::string GetDirectoryPath() override;
};

class CGUIWindowPVRRadioSearch : public CGUIWindowPVRSearchBase
{
public:
  CGUIWindowPVRRadioSearch() : CGUIWindowPVRSearchBase(true, WINDOW_RADIO_SEARCH, "MyPVRSearch.xml")
  {
  }

protected:
  std::string GetRootPath() override;
  std::string GetStartFolder(const std::string& dir) override;
  std::string GetDirectoryPath() override;
};
} // namespace PVR
