/*
 *  Copyright (C) 2026 Team Kodi
 *  This file is part of Kodi - https://kodi.tv
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *  See LICENSES/README.md for more information.
 */

#pragma once

#include <string>

#include <vulkan/vulkan.h>

namespace KODI::QTUI
{

//! The host's Vulkan instance.
struct SVulkanInstance
{
  VkInstance instance{VK_NULL_HANDLE};
  uint32_t apiVersion{0};
  bool validation{false};
  VkDebugUtilsMessengerEXT messenger{VK_NULL_HANDLE};

  //! \param validation enable VK_LAYER_KHRONOS_validation, messages to stderr
  bool Create(bool validation, std::string& error);
  void Destroy();
};

//! A device with one graphics queue on the GPU of a DRM node, with what sharing dma-bufs needs.
struct SVulkanDevice
{
  VkPhysicalDevice physical{VK_NULL_HANDLE};
  VkDevice device{VK_NULL_HANDLE};
  uint32_t queueFamily{0};
  VkQueue queue{VK_NULL_HANDLE};
  VkPhysicalDeviceProperties properties{};
  VkPhysicalDeviceDriverProperties driver{};
  int64_t renderMajor{-1};
  int64_t renderMinor{-1};

  PFN_vkGetMemoryFdPropertiesKHR GetMemoryFdProperties{nullptr};
  PFN_vkGetSemaphoreFdKHR GetSemaphoreFd{nullptr};
  PFN_vkImportSemaphoreFdKHR ImportSemaphoreFd{nullptr};

  //! \param drmFd an open primary or render node of the GPU
  bool Create(const SVulkanInstance& instance, int drmFd, std::string& error);
  void Destroy();

  int MemoryType(uint32_t bits) const;
};

} // namespace KODI::QTUI
