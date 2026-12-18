/* Offline ELAN 80x80 matcher interface. LGPL-2.1-or-later. */
#pragma once
#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct
{
  float score;
  float correlation;
  float overlap;
  float dx;
  float dy;
  int   angle;
  int   view;
} ElanTouchMatch;

/* Input buffers hold 80x80 float32 images. Patterns may both be NULL. */
/* Returns 0 on success, -1 for invalid input, -2 for a matcher failure. */
int elan_touch_match (const float    *views,
                      size_t          view_count,
                      const float    *probe,
                      const float    *ridge_pattern,
                      const float    *detail_pattern,
                      ElanTouchMatch *result);

#ifdef __cplusplus
}
#endif
