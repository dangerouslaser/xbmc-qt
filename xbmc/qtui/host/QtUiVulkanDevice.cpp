/*
 *  Copyright (C) 2026 Team Kodi
 *  This file is part of Kodi - https://kodi.tv
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *  See LICENSES/README.md for more information.
 */

#include "QtUiVulkanDevice.h"

#include "QtUiLog.h"

#include <algorithm>
#include <cstring>
#include <vector>

#include <sys/stat.h>
#include <sys/sysmacros.h>

using namespace KODI::QTUI;

namespace
{

VKAPI_ATTR VkBool32 VKAPI_CALL OnMessage(VkDebugUtilsMessageSeverityFlagBitsEXT severity,
                                         VkDebugUtilsMessageTypeFlagsEXT,
                                         const VkDebugUtilsMessengerCallbackDataEXT* data,
                                         void*)
{
  Log(severity & VK_DEBUG_UTILS_MESSAGE_SEVERITY_ERROR_BIT_EXT ? LogLevel::ERROR
                                                               : LogLevel::WARNING,
      std::string("vulkan: ") + data->pMessage);
  return VK_FALSE;
}

const char* const DEVICE_EXTENSIONS[] = {
    VK_KHR_EXTERNAL_MEMORY_FD_EXTENSION_NAME,
    VK_EXT_EXTERNAL_MEMORY_DMA_BUF_EXTENSION_NAME,
    VK_EXT_IMAGE_DRM_FORMAT_MODIFIER_EXTENSION_NAME,
    VK_KHR_EXTERNAL_SEMAPHORE_FD_EXTENSION_NAME,
    VK_EXT_QUEUE_FAMILY_FOREIGN_EXTENSION_NAME,
};

bool HasExtension(VkPhysicalDevice device, const char* name)
{
  uint32_t count = 0;
  vkEnumerateDeviceExtensionProperties(device, nullptr, &count, nullptr);
  std::vector<VkExtensionProperties> extensions(count);
  vkEnumerateDeviceExtensionProperties(device, nullptr, &count, extensions.data());
  return std::any_of(extensions.begin(), extensions.end(), [name](const auto& e) {
    return std::strcmp(e.extensionName, name) == 0;
  });
}

} // namespace

bool SVulkanInstance::Create(bool enableValidation, std::string& error)
{
  validation = enableValidation;
  apiVersion = VK_API_VERSION_1_0;
  vkEnumerateInstanceVersion(&apiVersion);
  apiVersion = std::min<uint32_t>(apiVersion, VK_API_VERSION_1_3);

  VkApplicationInfo app{VK_STRUCTURE_TYPE_APPLICATION_INFO};
  app.pApplicationName = "kodi";
  app.apiVersion = apiVersion;
  const char* layer = "VK_LAYER_KHRONOS_validation";
  const char* debugUtils = VK_EXT_DEBUG_UTILS_EXTENSION_NAME;
  VkInstanceCreateInfo info{VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO};
  info.pApplicationInfo = &app;
  if (validation)
  {
    info.enabledLayerCount = 1;
    info.ppEnabledLayerNames = &layer;
    info.enabledExtensionCount = 1;
    info.ppEnabledExtensionNames = &debugUtils;
  }
  if (vkCreateInstance(&info, nullptr, &instance) != VK_SUCCESS)
  {
    error = validation ? "vkCreateInstance failed (is the validation layer installed?)"
                       : "vkCreateInstance failed";
    instance = VK_NULL_HANDLE;
    return false;
  }
  if (validation)
  {
    auto create = reinterpret_cast<PFN_vkCreateDebugUtilsMessengerEXT>(
        vkGetInstanceProcAddr(instance, "vkCreateDebugUtilsMessengerEXT"));
    VkDebugUtilsMessengerCreateInfoEXT m{VK_STRUCTURE_TYPE_DEBUG_UTILS_MESSENGER_CREATE_INFO_EXT};
    m.messageSeverity = VK_DEBUG_UTILS_MESSAGE_SEVERITY_ERROR_BIT_EXT |
                        VK_DEBUG_UTILS_MESSAGE_SEVERITY_WARNING_BIT_EXT;
    m.messageType = VK_DEBUG_UTILS_MESSAGE_TYPE_GENERAL_BIT_EXT |
                    VK_DEBUG_UTILS_MESSAGE_TYPE_VALIDATION_BIT_EXT;
    m.pfnUserCallback = OnMessage;
    if (create)
      create(instance, &m, nullptr, &messenger);
  }
  return true;
}

void SVulkanInstance::Destroy()
{
  if (!instance)
    return;
  if (messenger)
  {
    auto destroy = reinterpret_cast<PFN_vkDestroyDebugUtilsMessengerEXT>(
        vkGetInstanceProcAddr(instance, "vkDestroyDebugUtilsMessengerEXT"));
    if (destroy)
      destroy(instance, messenger, nullptr);
    messenger = VK_NULL_HANDLE;
  }
  vkDestroyInstance(instance, nullptr);
  instance = VK_NULL_HANDLE;
}

bool SVulkanDevice::Create(const SVulkanInstance& vk, int drmFd, std::string& error)
{
  struct stat node{};
  if (fstat(drmFd, &node) != 0 || !S_ISCHR(node.st_mode))
  {
    error = "the DRM fd is not a device node";
    return false;
  }
  const int64_t nodeMajor = major(node.st_rdev);
  const int64_t nodeMinor = minor(node.st_rdev);

  // The GPU behind the node, whichever of its nodes it is.
  uint32_t count = 0;
  vkEnumeratePhysicalDevices(vk.instance, &count, nullptr);
  std::vector<VkPhysicalDevice> devices(count);
  vkEnumeratePhysicalDevices(vk.instance, &count, devices.data());
  for (VkPhysicalDevice d : devices)
  {
    if (!HasExtension(d, VK_EXT_PHYSICAL_DEVICE_DRM_EXTENSION_NAME))
      continue;
    VkPhysicalDeviceDrmPropertiesEXT drm{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_DRM_PROPERTIES_EXT};
    VkPhysicalDeviceProperties2 props{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PROPERTIES_2, &drm};
    vkGetPhysicalDeviceProperties2(d, &props);
    const bool primary =
        drm.hasPrimary && drm.primaryMajor == nodeMajor && drm.primaryMinor == nodeMinor;
    const bool render =
        drm.hasRender && drm.renderMajor == nodeMajor && drm.renderMinor == nodeMinor;
    if (primary || render)
    {
      physical = d;
      if (drm.hasRender)
      {
        renderMajor = drm.renderMajor;
        renderMinor = drm.renderMinor;
      }
      break;
    }
  }
  if (!physical)
  {
    error = "no Vulkan device for DRM node " + std::to_string(nodeMajor) + ":" +
            std::to_string(nodeMinor);
    return false;
  }
  if (renderMajor < 0)
  {
    error = "the Vulkan device has no render node";
    return false;
  }

  driver.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_DRIVER_PROPERTIES;
  VkPhysicalDeviceProperties2 props{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PROPERTIES_2, &driver};
  vkGetPhysicalDeviceProperties2(physical, &props);
  properties = props.properties;

  for (const char* extension : DEVICE_EXTENSIONS)
  {
    if (!HasExtension(physical, extension))
    {
      error = std::string("the Vulkan device lacks ") + extension;
      return false;
    }
  }

  vkGetPhysicalDeviceQueueFamilyProperties(physical, &count, nullptr);
  std::vector<VkQueueFamilyProperties> families(count);
  vkGetPhysicalDeviceQueueFamilyProperties(physical, &count, families.data());
  auto graphics = std::find_if(families.begin(), families.end(), [](const auto& f) {
    return (f.queueFlags & VK_QUEUE_GRAPHICS_BIT) != 0;
  });
  if (graphics == families.end())
  {
    error = "the Vulkan device has no graphics queue";
    return false;
  }
  queueFamily = static_cast<uint32_t>(graphics - families.begin());

  // Qt assumes every feature an imported device supports is enabled, as on a device it
  // creates itself: all of them but robustness (qrhivulkan.cpp).
  const uint32_t api = std::min(vk.apiVersion, properties.apiVersion);
  VkPhysicalDeviceVulkan13Features features13{
      VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_3_FEATURES};
  VkPhysicalDeviceVulkan12Features features12{
      VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_2_FEATURES};
  VkPhysicalDeviceVulkan11Features features11{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_1_FEATURES,
                                              &features12};
  VkPhysicalDeviceFeatures2 features{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2};
  if (api >= VK_API_VERSION_1_2)
  {
    features.pNext = &features11;
    if (api >= VK_API_VERSION_1_3)
      features12.pNext = &features13;
  }
  vkGetPhysicalDeviceFeatures2(physical, &features);
  features.features.robustBufferAccess = VK_FALSE;
  features13.robustImageAccess = VK_FALSE;

  const float priority = 1.0f;
  VkDeviceQueueCreateInfo queueInfo{VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO};
  queueInfo.queueFamilyIndex = queueFamily;
  queueInfo.queueCount = 1;
  queueInfo.pQueuePriorities = &priority;
  VkDeviceCreateInfo deviceInfo{VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO, &features};
  deviceInfo.queueCreateInfoCount = 1;
  deviceInfo.pQueueCreateInfos = &queueInfo;
  deviceInfo.enabledExtensionCount = std::size(DEVICE_EXTENSIONS);
  deviceInfo.ppEnabledExtensionNames = DEVICE_EXTENSIONS;
  if (vkCreateDevice(physical, &deviceInfo, nullptr, &device) != VK_SUCCESS)
  {
    error = "vkCreateDevice failed";
    device = VK_NULL_HANDLE;
    return false;
  }
  vkGetDeviceQueue(device, queueFamily, 0, &queue);

  GetMemoryFdProperties = reinterpret_cast<PFN_vkGetMemoryFdPropertiesKHR>(
      vkGetDeviceProcAddr(device, "vkGetMemoryFdPropertiesKHR"));
  GetSemaphoreFd =
      reinterpret_cast<PFN_vkGetSemaphoreFdKHR>(vkGetDeviceProcAddr(device, "vkGetSemaphoreFdKHR"));
  ImportSemaphoreFd = reinterpret_cast<PFN_vkImportSemaphoreFdKHR>(
      vkGetDeviceProcAddr(device, "vkImportSemaphoreFdKHR"));
  return true;
}

void SVulkanDevice::Destroy()
{
  if (device)
  {
    vkDeviceWaitIdle(device);
    vkDestroyDevice(device, nullptr);
  }
  device = VK_NULL_HANDLE;
  queue = VK_NULL_HANDLE;
}

int SVulkanDevice::MemoryType(uint32_t bits) const
{
  VkPhysicalDeviceMemoryProperties memory;
  vkGetPhysicalDeviceMemoryProperties(physical, &memory);
  for (uint32_t i = 0; i < memory.memoryTypeCount; ++i)
  {
    if (bits & (1u << i))
      return static_cast<int>(i);
  }
  return -1;
}
