/* ELAN settled-touch accumulator. LGPL-2.1-or-later. */
#pragma once
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct ElanTouchCondition ElanTouchCondition;

/* All buffers contain 80x80 pixels. Gain must be finite and positive. */
ElanTouchCondition *elan_touch_condition_new (const float *background,
                                              const float *gain);
/* Returns 0 while collecting, 1 after a stable run, or -1 on invalid input. */
int elan_touch_condition_add (ElanTouchCondition *state,
                              const uint16_t     *frame);
/* Returns 0 for a valid settled touch, -1 if the finger did not settle. */
int elan_touch_condition_finish (ElanTouchCondition *state,
                                 float              *image);
void elan_touch_condition_free (ElanTouchCondition *state);
/* Returns 1 for the same placement, 0 for a different one, -1 on error. */
int elan_touch_same_placement (const float *first,
                               const float *second);

#ifdef __cplusplus
}
#endif
