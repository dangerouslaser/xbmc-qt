/* SPDX-License-Identifier: GPL-3.0-or-later */
#ifndef DVBRIDGE_CORE_H
#define DVBRIDGE_CORE_H
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif

struct dvbridge_context;
struct dvbridge_candidate;
/* Render-thread confined. Destroy all candidates before their owning context. */

struct dvbridge_geometry {
    int source_width, source_height;
    int x, y, width, height;
};

struct dvbridge_context *dvbridge_create(void);
void dvbridge_destroy(struct dvbridge_context *context);
void dvbridge_reset(struct dvbridge_context *context);

/* No state advances until presentation succeeds and commit is called. The metadata must hold
 * exactly one L1 block: only graphics frames (dvbridge_prepare_graphics) are serialized here. */
struct dvbridge_candidate *dvbridge_prepare(
    const struct dvbridge_context *context, const void *metadata, size_t bytes,
    double pts, struct dvbridge_geometry geometry, bool fel_reconstructed);
void dvbridge_candidate_destroy(struct dvbridge_candidate *candidate);
bool dvbridge_commit(struct dvbridge_context *context, const struct dvbridge_candidate *candidate);
const uint32_t *dvbridge_packets(const struct dvbridge_candidate *candidate, unsigned *count);

/* A graphics-only frame (no video, full raster): static metadata from 12-bit
 * PQ codes, no reshaping, one L1 block, full-raster L5 (added by the
 * serializer). The frame itself is packed by dvbridge_gl_pack_graphics. */
struct dvbridge_candidate *dvbridge_prepare_graphics(
    const struct dvbridge_context *context, unsigned min_pq, unsigned max_pq,
    unsigned avg_pq, double pts);

/* Whether the metadata reconstructs a full enhancement layer (FEL): residuals
 * enabled and not the trivial NLQ a Profile 7 MEL carries. */
bool dvbridge_fel_active(const void *metadata, size_t bytes);

#ifdef __cplusplus
}
#endif
#endif
