/*
 *  Copyright (C) 2026 Team Kodi
 *  This file is part of Kodi - https://kodi.tv
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *  See LICENSES/README.md for more information.
 */

#pragma once

#include "QtUiBackend.h"

#include <optional>
#include <vector>

namespace KODI::QTUI
{

/*!
 * \brief A directory listed again, against the rows it had: the rows of \p next that differ
 * from those of \p had, if both have the same keys in the same order. Otherwise nullopt: the
 * rows are another list.
 * \param row the ItemRow of an element of \p had or \p next
 */
template<typename Rows, typename Get>
std::optional<std::vector<size_t>> ChangedRows(const Rows& had, const Rows& next, Get row)
{
  if (had.size() != next.size())
    return std::nullopt;
  for (size_t i = 0; i < had.size(); ++i)
  {
    if (row(had[i]).key != row(next[i]).key)
      return std::nullopt;
  }
  std::vector<size_t> changed;
  for (size_t i = 0; i < had.size(); ++i)
  {
    if (!(row(had[i]) == row(next[i])))
      changed.push_back(i);
  }
  return changed;
}

/*!
 * \brief A library item listed again has no art until Kodi's thumb loader has been at it. Until
 * then its row keeps the art of \p had, the row of the same key read before, so the art is not
 * sent away and back; once \p filled, the row has the art the loader found, none included.
 */
inline void HoldArt(ItemRow& row, bool filled, const ItemRow* had)
{
  if (!filled && had)
    row.art = had->art;
}

} // namespace KODI::QTUI
