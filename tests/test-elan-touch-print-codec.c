#include "print-codec.h"
#include <math.h>
#include <string.h>

static void
roundtrip (void)
{
  guint8 key[ELAN_TOUCH_KEY_BYTES] = { 1 };
  guint8 wrong_key[ELAN_TOUCH_KEY_BYTES] = { 2 };
  const gsize count = 2;
  float *input = g_new (float, count * ELAN_TOUCH_PIXELS);

  for (gsize i = 0; i < count * ELAN_TOUCH_PIXELS; i++)
    input[i] = (float) i / 8;
  GBytes *sealed = NULL;
  g_assert_true (elan_touch_print_seal (input, count, key, &sealed, NULL));
  g_assert_nonnull (sealed);
  float *output = NULL;
  gsize actual_count = 0;
  g_assert_true (elan_touch_print_open (sealed, key, &output, &actual_count, NULL));
  g_assert_cmpuint (actual_count, ==, count);
  g_assert_cmpmem (input, count * ELAN_TOUCH_PIXELS * sizeof (float),
                   output, count * ELAN_TOUCH_PIXELS * sizeof (float));
  elan_touch_print_clear (output, actual_count);
  g_assert_false (elan_touch_print_open (sealed, wrong_key, &output, &actual_count, NULL));

  gsize sealed_size;
  const guint8 *bytes = g_bytes_get_data (sealed, &sealed_size);
  guint8 *modified = g_memdup2 (bytes, sealed_size);
  modified[sealed_size - 1] ^= 1;
  GBytes *corrupt = g_bytes_new_take (modified, sealed_size);
  g_assert_false (elan_touch_print_open (corrupt, key, &output, &actual_count, NULL));
  g_bytes_unref (corrupt);
  g_bytes_unref (sealed);

  input[0] = NAN;
  g_assert_false (elan_touch_print_seal (input, count, key, &sealed, NULL));
  elan_touch_print_clear (input, count);
}

int
main (int argc, char **argv)
{
  g_test_init (&argc, &argv, NULL);
  g_test_add_func ("/elan-touch/print-codec", roundtrip);
  return g_test_run ();
}
