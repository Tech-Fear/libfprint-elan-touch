#include "map-store.h"

static void
map_roundtrip (void)
{
  guint8 key[ELAN_TOUCH_KEY_BYTES] = { 7 };
  guint8 wrong_key[ELAN_TOUCH_KEY_BYTES] = { 8 };
  float *input = g_new (float, ELAN_TOUCH_MAP_PIXELS);

  for (gsize i = 0; i < ELAN_TOUCH_MAP_PIXELS; i++)
    input[i] = i < ELAN_TOUCH_PIXELS ? 1.0f : (float) i / 10000.0f;
  GBytes *sealed = NULL;
  g_assert_true (elan_touch_maps_seal (input, key, &sealed, NULL));
  float *output = NULL;
  g_assert_true (elan_touch_maps_open (sealed, key, &output, NULL));
  g_assert_cmpmem (input, ELAN_TOUCH_MAP_PIXELS * sizeof (float),
                   output, ELAN_TOUCH_MAP_PIXELS * sizeof (float));
  elan_touch_print_clear (output, ELAN_TOUCH_MAP_COUNT);
  g_assert_false (elan_touch_maps_open (sealed, wrong_key, &output, NULL));
  gsize count = 0;
  g_assert_false (elan_touch_print_open (sealed, key, &output, &count, NULL));
  g_bytes_unref (sealed);
  input[0] = 0;
  g_assert_false (elan_touch_maps_seal (input, key, &sealed, NULL));
  elan_touch_print_clear (input, ELAN_TOUCH_MAP_COUNT);
}

int
main (int argc, char **argv)
{
  g_test_init (&argc, &argv, NULL);
  g_test_add_func ("/elan-touch/map-store", map_roundtrip);
  return g_test_run ();
}
