/*
 *  Copyright (C) 2026 Team Kodi
 *  This file is part of Kodi - https://kodi.tv
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *  See LICENSES/README.md for more information.
 */

#pragma once

struct DVPresenterFrame;

class IDVPresenterSource
{
public:
  /*!
   * \brief Presenter thread: the frame for the coming refresh, as FrameMove() and Render() choose
   * it on the main thread when there is no presenter
   * \return false: none (nothing to present, or the presenter is not this source's any more)
   */
  virtual bool PresenterTake(DVPresenterFrame& frame) = 0;
  //! The window's presenter takes over this source's presentation, or gives it back.
  virtual void SetPresenterEngaged(bool engaged) = 0;

protected:
  ~IDVPresenterSource() = default;
};
