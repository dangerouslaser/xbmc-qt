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
#include <set>
#include <string>
#include <tuple>

namespace KODI::QTUI
{

/*!
 * \brief The state model of a backend without Kodi: values set by name, as fixtures and
 * scripts give them, handed out as IBackend::TakeStateChanges() does.
 */
class CStateStore
{
public:
  CStateStore();

  /*!
   * \brief Set a value and mark it changed, e.g. "player.active" "true", "playback.time"
   * "5000", "skin.bool.HomeMenuNoMovieButton" "true"; see the player's README.md.
   * \param nowMs the frame clock, for playback samples
   * \return false if there is no value of that name
   */
  bool Set(const std::string& name, const std::string& value, int64_t nowMs);
  //! Mark domains changed without changing them.
  void Touch(uint32_t domains) { m_dirty |= domains; }

  //! The current value of every domain; change it, then Touch() what changed.
  StateBatch state;
  //! The value of a key nobody set; null: unset
  std::function<StateValue(const StateKey&)> defaults;

  void Subscribe(uint32_t domains);
  StateValue Watch(const StateKey& key);
  bool Take(StateBatch& batch);

  uint32_t Subscribed() const { return m_subscribed; }
  size_t Watched() const { return m_watched.size(); }
  int Takes() const { return m_takes; }

private:
  using Key = std::tuple<int, std::string, std::string>;
  static Key KeyOf(const StateKey& key);
  StateValue& Value(const StateKey& key);
  void Changed(const StateKey& key);

  uint32_t m_dirty;
  uint32_t m_subscribed{0};
  std::map<Key, StateValue> m_values;
  std::set<Key> m_watched;
  std::set<Key> m_changed;
  int m_takes{0};
};

} // namespace KODI::QTUI
