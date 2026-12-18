/* ELAN sensor map storage. LGPL-2.1-or-later. */
#include "map-store.h"
#include <math.h>
#include <sodium.h>
#include <string.h>

#define MAP_CONTEXT "elan-touch/calibration/maps/v1"

static gboolean
derive_map_key (const guint8 key[ELAN_TOUCH_KEY_BYTES],
                guint8 map_key[ELAN_TOUCH_KEY_BYTES], GError **error)
{
  if (!key || sodium_init () < 0 ||
      crypto_generichash (map_key, ELAN_TOUCH_KEY_BYTES,
                          (const guint8 *) MAP_CONTEXT, sizeof (MAP_CONTEXT) - 1,
                          key, ELAN_TOUCH_KEY_BYTES) != 0)
    {
      g_set_error_literal (error, G_IO_ERROR, G_IO_ERROR_FAILED,
                           "Cannot derive ELAN map key");
      return FALSE;
    }
  return TRUE;
}

gboolean
elan_touch_load_credential (guint8 key[ELAN_TOUCH_KEY_BYTES], GError **error)
{
  const gchar *directory = g_getenv ("CREDENTIALS_DIRECTORY");

  if (!directory || !key)
    {
      g_set_error_literal (error, G_IO_ERROR, G_IO_ERROR_PERMISSION_DENIED,
                           "ELAN credential is unavailable");
      return FALSE;
    }
  g_autofree gchar *path = g_build_filename (directory, "elan-key", NULL);
  gchar *contents = NULL;
  gsize length = 0;
  if (!g_file_get_contents (path, &contents, &length, error))
    return FALSE;
  const gboolean valid = length == ELAN_TOUCH_KEY_BYTES;
  if (valid)
    memcpy (key, contents, ELAN_TOUCH_KEY_BYTES);
  sodium_memzero (contents, length);
  g_free (contents);
  if (!valid)
    {
      g_set_error_literal (error, G_IO_ERROR, G_IO_ERROR_INVALID_DATA,
                           "Invalid ELAN credential length");
      return FALSE;
    }
  return TRUE;
}

gboolean
elan_touch_maps_seal (const float maps[ELAN_TOUCH_MAP_PIXELS],
                      const guint8 key[ELAN_TOUCH_KEY_BYTES],
                      GBytes **sealed, GError **error)
{
  if (!maps)
    {
      g_set_error_literal (error, G_IO_ERROR, G_IO_ERROR_INVALID_DATA,
                           "Missing ELAN calibration maps");
      return FALSE;
    }
  for (gsize i = 0; i < ELAN_TOUCH_PIXELS; i++)
    if (!isfinite (maps[i]) || maps[i] <= 0)
      {
        g_set_error_literal (error, G_IO_ERROR, G_IO_ERROR_INVALID_DATA,
                             "Invalid ELAN gain map");
        return FALSE;
      }
  guint8 map_key[ELAN_TOUCH_KEY_BYTES];
  if (!derive_map_key (key, map_key, error))
    return FALSE;
  const gboolean result = elan_touch_print_seal (maps, ELAN_TOUCH_MAP_COUNT,
                                                 map_key, sealed, error);
  sodium_memzero (map_key, sizeof (map_key));
  return result;
}

gboolean
elan_touch_maps_open (GBytes *sealed, const guint8 key[ELAN_TOUCH_KEY_BYTES],
                      float **maps, GError **error)
{
  if (!maps)
    {
      g_set_error_literal (error, G_IO_ERROR, G_IO_ERROR_INVALID_DATA,
                           "Missing ELAN map output");
      return FALSE;
    }
  *maps = NULL;
  guint8 map_key[ELAN_TOUCH_KEY_BYTES];
  if (!derive_map_key (key, map_key, error))
    return FALSE;
  gsize count = 0;
  const gboolean opened = elan_touch_print_open (sealed, map_key, maps, &count, error);
  sodium_memzero (map_key, sizeof (map_key));
  if (!opened)
    return FALSE;
  if (count != ELAN_TOUCH_MAP_COUNT)
    {
      elan_touch_print_clear (*maps, count);
      *maps = NULL;
      g_set_error_literal (error, G_IO_ERROR, G_IO_ERROR_INVALID_DATA,
                           "Wrong number of ELAN calibration maps");
      return FALSE;
    }
  for (gsize i = 0; i < ELAN_TOUCH_PIXELS; i++)
    if (!isfinite ((*maps)[i]) || (*maps)[i] <= 0)
      {
        elan_touch_print_clear (*maps, count);
        *maps = NULL;
        g_set_error_literal (error, G_IO_ERROR, G_IO_ERROR_INVALID_DATA,
                             "Invalid ELAN gain map");
        return FALSE;
      }
  return TRUE;
}
