/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "DVPrivateScanout.h"

bool CDVPrivateScanout::Initialize(gbm_device* device, unsigned width, unsigned height,
                                   unsigned buffers)
{
  if (!device || m_initialized || !width || !height || buffers < 2 || buffers > kMaxBuffers)
    return false;
  dv_scanout_slots_init(&m_slots);
  m_initialized = true;
  m_buffers = buffers;
  m_width = width;
  m_height = height;
  for (unsigned slot = 0; slot < m_buffers; ++slot)
  {
    m_bo[slot] = gbm_bo_create(device, width, height, GBM_FORMAT_ARGB8888,
        GBM_BO_USE_RENDERING | GBM_BO_USE_SCANOUT | GBM_BO_USE_LINEAR);
    if (!m_bo[slot]) return false;
  }
  return true;
}
bool CDVPrivateScanout::InitializeImages(gbm_device* device, const std::vector<uint64_t>& modifiers)
{
  if (!m_initialized || !device || modifiers.empty() || m_image[0])
    return false;
  for (unsigned slot = 0; slot < m_buffers; ++slot)
  {
    m_image[slot] = gbm_bo_create_with_modifiers2(device, m_width, m_height, GBM_FORMAT_ARGB8888,
        modifiers.data(), modifiers.size(), GBM_BO_USE_RENDERING | GBM_BO_USE_SCANOUT);
    if (!m_image[slot])
    {
      CloseImages();
      return false;
    }
  }
  return true;
}
void CDVPrivateScanout::CloseImages()
{
  for (gbm_bo*& image : m_image)
  {
    if (image) gbm_bo_destroy(image);
    image = nullptr;
  }
}
bool CDVPrivateScanout::Begin(uint64_t frame, int64_t pts)
{ return m_initialized && dv_scanout_slots_acquire(&m_slots,{frame,pts},&m_lease) == 0; }
bool CDVPrivateScanout::Written(dv_scanout_outcome outcome, bool image)
{
  if (!m_initialized || dv_scanout_slots_written(&m_slots,&m_lease,outcome) != 0) return false;
  if (outcome == DV_SCANOUT_ACCEPTED) m_drewImage[m_lease.slot] = image;
  return true;
}
bool CDVPrivateScanout::Presented(bool success)
{ return m_initialized && dv_scanout_slots_committed(&m_slots,&m_lease,success ? DV_SCANOUT_ACCEPTED : DV_SCANOUT_REJECTED) == 0; }
bool CDVPrivateScanout::Queued()
{ return m_initialized && m_buffers == kMaxBuffers && dv_scanout_slots_queue(&m_slots,&m_lease) == 0; }
bool CDVPrivateScanout::Flipped()
{ return m_initialized && dv_scanout_slots_flipped(&m_slots) == 0; }
bool CDVPrivateScanout::ResetStream()
{ return !m_initialized || dv_scanout_slots_reset_stream(&m_slots) == 0; }
void CDVPrivateScanout::Drained()
{ if (m_initialized) dv_scanout_slots_drained(&m_slots); }
bool CDVPrivateScanout::Replaced()
{
  if (!m_initialized) return true;
  if (m_slots.writing || m_slots.quarantined) return false;
  dv_scanout_slots_restored(&m_slots);
  return true;
}
bool CDVPrivateScanout::CanClose() const
{ return !m_initialized || dv_scanout_slots_can_destroy(&m_slots); }
bool CDVPrivateScanout::Close()
{
  if (!CanClose()) return false;
  for (unsigned slot=0;slot<kMaxBuffers;++slot)
  {
    if (m_bo[slot]) gbm_bo_destroy(m_bo[slot]);
    m_bo[slot]=nullptr;
  }
  CloseImages();
  m_initialized=false;
  return true;
}
