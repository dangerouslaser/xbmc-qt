/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Own frame metadata and commit serializer state only after a successful presentation. */
#include "dvbridge_core.h"
#include "dvbridge_metadata.h"
#include <libavutil/mem.h>

struct dvbridge_context {
    struct dvbridge_dv state;
    uint64_t revision;
};

struct dvbridge_candidate {
    struct dvbridge_dv state;
    const struct dvbridge_context *owner;
    uint64_t revision;
};

struct dvbridge_context *dvbridge_create(void)
{
    return calloc(1, sizeof(struct dvbridge_context));
}

void dvbridge_destroy(struct dvbridge_context *context)
{
    free(context);
}

void dvbridge_reset(struct dvbridge_context *context)
{
    if (!context) return;
    memset(&context->state, 0, sizeof(context->state));
    ++context->revision;
}

struct dvbridge_candidate *dvbridge_prepare(
    const struct dvbridge_context *context, const void *metadata, size_t bytes,
    double pts, struct dvbridge_geometry geometry, bool fel_reconstructed)
{
    if (!context || !metadata || (uintptr_t)metadata % _Alignof(AVDOVIMetadata)) return NULL;
    if (geometry.source_width <= 0 || geometry.source_width > 3840 ||
        geometry.source_height <= 0 || geometry.source_height > 2160 ||
        geometry.x < 0 || geometry.x > 3840 || geometry.y < 0 || geometry.y > 2160 ||
        geometry.width <= 0 || geometry.width > 3840 ||
        geometry.height <= 0 || geometry.height > 2160) return NULL;
    const AVDOVIMetadata *m = metadata;
    if (!dvbridge_dv_bounds(m, bytes)) return NULL;
    struct dvbridge_candidate *candidate = calloc(1, sizeof(*candidate));
    if (!candidate) return NULL;
    candidate->state = context->state;
    candidate->owner = context;
    candidate->revision = context->revision;
    candidate->state.fel_verified = fel_reconstructed;
    if (!dvbridge_dv_geometry(&candidate->state, geometry.source_width, geometry.source_height,
            geometry.x, geometry.y, geometry.width, geometry.height) ||
        !dvbridge_dv_metadata(&candidate->state, m, pts)) {
        free(candidate);
        return NULL;
    }
    return candidate;
}

void dvbridge_candidate_destroy(struct dvbridge_candidate *candidate)
{
    free(candidate);
}

bool dvbridge_commit(struct dvbridge_context *context, const struct dvbridge_candidate *candidate)
{
    if (!context || !candidate || candidate->owner != context ||
        candidate->revision != context->revision) return false;
    context->state = candidate->state;
    ++context->revision;
    return true;
}

const uint32_t *dvbridge_packets(const struct dvbridge_candidate *candidate, unsigned *count)
{
    if (count) *count = candidate ? candidate->state.count : 0;
    return candidate ? candidate->state.packets : NULL;
}

struct dvbridge_candidate *dvbridge_prepare_graphics(
    const struct dvbridge_context *context, unsigned min_pq, unsigned max_pq,
    unsigned avg_pq, double pts)
{
    if (!context || !(min_pq <= avg_pq && avg_pq <= max_pq && max_pq <= 4095))
        return NULL;
    size_t size = 0;
    AVDOVIMetadata *graphics = av_dovi_metadata_alloc(&size);
    if (!graphics)
        return NULL;
    AVDOVIRpuDataHeader *header = av_dovi_get_header(graphics);
    AVDOVIColorMetadata *color = av_dovi_get_color(graphics);
    header->disable_residual_flag = 1;
    color->signal_eotf = 65535;
    color->signal_color_space = 0;
    color->source_min_pq = min_pq;
    color->source_max_pq = max_pq;
    graphics->num_ext_blocks = 1;
    AVDOVIDmData *l1 = av_dovi_get_ext(graphics, 0);
    memset(l1, 0, sizeof(*l1));
    l1->level = 1;
    l1->l1.min_pq = min_pq;
    l1->l1.max_pq = max_pq;
    l1->l1.avg_pq = avg_pq;
    const struct dvbridge_geometry geometry = {3840, 2160, 0, 0, 3840, 2160};
    struct dvbridge_candidate *candidate =
        dvbridge_prepare(context, graphics, size, pts, geometry, false);
    av_free(graphics);
    return candidate;
}

bool dvbridge_fel_active(const void *metadata, size_t bytes)
{
    if (!metadata || (uintptr_t)metadata % _Alignof(AVDOVIMetadata) ||
        !dvbridge_dv_bounds(metadata, bytes))
        return false;
    const AVDOVIMetadata *m = metadata;
    return !av_dovi_get_header(m)->disable_residual_flag && !dvbridge_dv_is_mel(m);
}
