/* ELAN sensor map storage. LGPL-2.1-or-later. */
#pragma once
#include "print-codec.h"

#define ELAN_TOUCH_MAP_COUNT 3u
#define ELAN_TOUCH_MAP_PIXELS (ELAN_TOUCH_MAP_COUNT * ELAN_TOUCH_PIXELS)

gboolean elan_touch_load_credential (guint8   key[ELAN_TOUCH_KEY_BYTES],
                                     GError **error);
gboolean elan_touch_maps_seal (const float  maps[ELAN_TOUCH_MAP_PIXELS],
                               const guint8 key[ELAN_TOUCH_KEY_BYTES],
                               GBytes     **sealed,
                               GError     **error);
gboolean elan_touch_maps_open (GBytes      *sealed,
                               const guint8 key[ELAN_TOUCH_KEY_BYTES],
                               float      **maps,
                               GError     **error);
