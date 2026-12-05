// SPDX-License-Identifier: Apache-2.0
//
// The closed entry points of the depth module: the region of interest (its plan
// and the pipeline's region: sensitive preprocessing) and depth from disparity
// (postprocessing).
#include <depz/depth.h>

#include "common/abi.hpp"
#include "common/closed.hpp"

namespace depz::closed {
DEPZ_CLOSED_TABLE(DepthHooks, depth_hooks, depz_private_install_depth)
}  // namespace depz::closed

using depz::closed::depth_hooks;

extern "C" {

DEPZ_DEPTH_API depz_status depz_pipeline_set_roi(depz_pipeline *p, const depz_roi_t *roi) {
  DEPZ_CLOSED_CALL(depth_hooks(), pipeline_set_roi, p, roi);
}

DEPZ_DEPTH_API depz_status depz_pipeline_clear_roi(depz_pipeline *p) {
  DEPZ_CLOSED_CALL(depth_hooks(), pipeline_clear_roi, p);
}

DEPZ_DEPTH_API depz_status depz_plan_region(depz_context *ctx, const depz_region_query_t *q,
                                            depz_region_plan_t *out) {
  DEPZ_CLOSED_CALL(depth_hooks(), plan_region, ctx, q, out);
}

DEPZ_DEPTH_API depz_status depz_pipeline_disparity_to_depth(depz_pipeline *p, const depz_image_t *disparity,
                                                            float *out, int32_t out_stride_bytes) {
  DEPZ_CLOSED_CALL(depth_hooks(), pipeline_disparity_to_depth, p, disparity, out, out_stride_bytes);
}

}  // extern "C"
