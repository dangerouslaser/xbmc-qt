/* SPDX-License-Identifier: GPL-3.0-or-later */
/* The private scanout buffers' ownership (dv_scanout_slots.h), in Kodi
 * itself: yblod-engine/src/dv_scanout_slots.c, which the OpenCL engine
 * library exported, unchanged in behaviour. The Vulkan engine only writes
 * the buffers; this bookkeeping was always the caller's. */
#include "dv_scanout_slots.h"

#include <cstring>

namespace
{
// dv_status (yblod-engine/src/dv_engine.h)
constexpr int DV_OK = 0;
constexpr int DV_INVALID = -1;
constexpr int DV_IDENTITY = -6;
constexpr int DV_BACKEND = -8;

bool Matches(const dv_scanout_slots* p, const dv_scanout_lease* l)
{
  return l && l->serial == p->pending.serial && l->slot == p->pending.slot &&
         l->identity.frame_id == p->pending.identity.frame_id &&
         l->identity.pts == p->pending.identity.pts && l->packet_id == p->pending.packet_id &&
         l->refresh == p->pending.refresh;
}
} // namespace

extern "C"
{
void dv_scanout_slots_init(dv_scanout_slots* p)
{
  std::memset(p, 0, sizeof(*p));
  p->current = -1;
  p->queued = -1;
  p->refresh = 1;
}

int dv_scanout_slots_acquire(dv_scanout_slots* p, dv_scanout_identity id, dv_scanout_lease* out)
{
  if (!p || !out)
    return DV_INVALID;
  if (p->quarantined)
    return DV_BACKEND;
  if (p->writing || p->ready)
    return DV_SCANOUT_BUSY;
  if (p->serial == UINT64_MAX)
    return DV_BACKEND;
  unsigned slot = 0;
  while (static_cast<int>(slot) == p->current || static_cast<int>(slot) == p->queued)
    ++slot;
  const dv_scanout_lease lease{++p->serial, id, slot, p->packet_id, p->refresh};
  p->pending = lease;
  p->writing = 1;
  *out = lease;
  return DV_OK;
}

int dv_scanout_slots_written(dv_scanout_slots* p, const dv_scanout_lease* l,
                             dv_scanout_outcome result)
{
  if (!p || result < DV_SCANOUT_REJECTED || result > DV_SCANOUT_UNCERTAIN)
    return DV_INVALID;
  if (p->quarantined)
    return DV_BACKEND;
  if (!p->writing || !Matches(p, l))
    return DV_IDENTITY;
  if (result == DV_SCANOUT_UNCERTAIN)
  {
    p->quarantined = 1;
    return DV_BACKEND;
  }
  p->writing = 0;
  p->ready = result == DV_SCANOUT_ACCEPTED;
  if (!p->ready)
    p->refresh = 1;
  return DV_OK;
}

int dv_scanout_slots_committed(dv_scanout_slots* p, const dv_scanout_lease* l,
                               dv_scanout_outcome result)
{
  if (!p || result < DV_SCANOUT_REJECTED || result > DV_SCANOUT_UNCERTAIN)
    return DV_INVALID;
  if (p->quarantined)
    return DV_BACKEND;
  if (!p->ready || !Matches(p, l))
    return DV_IDENTITY;
  if (result == DV_SCANOUT_UNCERTAIN)
  {
    p->quarantined = 1;
    return DV_BACKEND;
  }
  if (result == DV_SCANOUT_ACCEPTED && p->queued >= 0)
    return DV_SCANOUT_BUSY;
  p->ready = 0;
  if (result == DV_SCANOUT_ACCEPTED)
  {
    p->current = static_cast<int>(l->slot);
    p->packet_id = (p->packet_id + 1) & 15u;
    p->refresh = 0;
  }
  else
    p->refresh = 1;
  return DV_OK;
}

int dv_scanout_slots_queue(dv_scanout_slots* p, const dv_scanout_lease* l)
{
  if (!p)
    return DV_INVALID;
  if (p->quarantined)
    return DV_BACKEND;
  if (!p->ready || !Matches(p, l))
    return DV_IDENTITY;
  if (p->queued >= 0)
    return DV_SCANOUT_BUSY;
  p->ready = 0;
  p->queued = static_cast<int>(l->slot);
  p->packet_id = (p->packet_id + 1) & 15u;
  p->refresh = 0;
  return DV_OK;
}

int dv_scanout_slots_flipped(dv_scanout_slots* p)
{
  if (!p)
    return DV_INVALID;
  if (p->quarantined)
    return DV_BACKEND;
  if (p->queued < 0)
    return DV_IDENTITY;
  p->current = p->queued;
  p->queued = -1;
  return DV_OK;
}

int dv_scanout_slots_reset_stream(dv_scanout_slots* p)
{
  if (!p)
    return DV_INVALID;
  if (p->quarantined)
    return DV_BACKEND;
  if (p->writing)
    return DV_SCANOUT_BUSY;
  p->ready = 0;
  p->packet_id = 0;
  p->refresh = 1;
  return DV_OK;
}

void dv_scanout_slots_drained(dv_scanout_slots* p)
{
  p->quarantined = 0;
  p->writing = 0;
  p->ready = 0;
  p->refresh = 1;
}

void dv_scanout_slots_restored(dv_scanout_slots* p)
{
  const uint64_t serial = p->serial;
  dv_scanout_slots_init(p);
  p->serial = serial;
}

int dv_scanout_slots_can_destroy(const dv_scanout_slots* p)
{
  return p && p->current < 0 && p->queued < 0 && !p->writing && !p->ready && !p->quarantined;
}
}
