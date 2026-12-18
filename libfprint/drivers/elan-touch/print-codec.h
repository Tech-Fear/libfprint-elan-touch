/* Encrypted ELAN touch print format. LGPL-2.1-or-later. */
#pragma once
#include <gio/gio.h>

#define ELAN_TOUCH_PIXELS (80u * 80u)
#define ELAN_TOUCH_MAX_VIEWS 64u
#define ELAN_TOUCH_KEY_BYTES 32u

gboolean elan_touch_print_seal (const float *views,
                                gsize        count,
                                const guint8 key[ELAN_TOUCH_KEY_BYTES],
                                GBytes     **sealed,
                                GError     **error);
gboolean elan_touch_print_open (GBytes      *sealed,
                                const guint8 key[ELAN_TOUCH_KEY_BYTES],
                                float      **views,
                                gsize       *count,
                                GError     **error);
void elan_touch_print_clear (float *views,
                             gsize  count);
