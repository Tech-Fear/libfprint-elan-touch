/* Encrypted ELAN touch print format. LGPL-2.1-or-later. */
#include "print-codec.h"
#include <math.h>
#include <sodium.h>
#include <string.h>

#define MAGIC "ELANT1"
#define MAGIC_SIZE 6u
#define HEADER_SIZE (MAGIC_SIZE + crypto_aead_xchacha20poly1305_ietf_NPUBBYTES)
#define ASSOCIATED_DATA "elan-touch/04f3:0c4f/print/v1"

static gboolean
fail_invalid (GError **error, const gchar *reason)
{
  g_set_error_literal (error, G_IO_ERROR, G_IO_ERROR_INVALID_DATA, reason);
  return FALSE;
}

void
elan_touch_print_clear (float *views, gsize count)
{
  if (views)
    {
      if (count <= ELAN_TOUCH_MAX_VIEWS)
        sodium_memzero (views, count * ELAN_TOUCH_PIXELS * sizeof (float));
      g_free (views);
    }
}

gboolean
elan_touch_print_seal (const float *views, gsize count,
                       const guint8 key[ELAN_TOUCH_KEY_BYTES],
                       GBytes **sealed, GError **error)
{
  if (!views || !key || !sealed || count == 0 || count > ELAN_TOUCH_MAX_VIEWS)
    return fail_invalid (error, "Invalid ELAN print input");
  if (sodium_init () < 0)
    return fail_invalid (error, "Crypto initialization failed");
  for (gsize i = 0; i < count * ELAN_TOUCH_PIXELS; i++)
    if (!isfinite (views[i]))
      return fail_invalid (error, "Non-finite ELAN print pixel");

  const gsize plain_size = 2 + count * ELAN_TOUCH_PIXELS * sizeof (float);
  guint8 *plain = g_malloc (plain_size);
  plain[0] = (guint8) count;
  plain[1] = (guint8) (count >> 8);
  for (gsize i = 0; i < count * ELAN_TOUCH_PIXELS; i++)
    {
      guint32 bits;
      memcpy (&bits, &views[i], sizeof (bits));
      bits = GUINT32_TO_LE (bits);
      memcpy (plain + 2 + i * sizeof (bits), &bits, sizeof (bits));
    }
  const gsize capacity = HEADER_SIZE + plain_size + crypto_aead_xchacha20poly1305_ietf_ABYTES;
  guint8 *blob = g_malloc (capacity);
  memcpy (blob, MAGIC, MAGIC_SIZE);
  randombytes_buf (blob + MAGIC_SIZE, crypto_aead_xchacha20poly1305_ietf_NPUBBYTES);
  unsigned long long encrypted_size = 0;
  const int status = crypto_aead_xchacha20poly1305_ietf_encrypt (
      blob + HEADER_SIZE, &encrypted_size, plain, plain_size,
      (const guint8 *) ASSOCIATED_DATA, sizeof (ASSOCIATED_DATA) - 1,
      NULL, blob + MAGIC_SIZE, key);
  sodium_memzero (plain, plain_size);
  g_free (plain);
  if (status != 0)
    {
      g_free (blob);
      return fail_invalid (error, "ELAN print encryption failed");
    }
  *sealed = g_bytes_new_take (blob, HEADER_SIZE + (gsize) encrypted_size);
  return TRUE;
}

gboolean
elan_touch_print_open (GBytes *sealed, const guint8 key[ELAN_TOUCH_KEY_BYTES],
                       float **views, gsize *count, GError **error)
{
  if (!sealed || !key || !views || !count)
    return fail_invalid (error, "Invalid ELAN print input");
  *views = NULL;
  *count = 0;
  if (sodium_init () < 0)
    return fail_invalid (error, "Crypto initialization failed");
  gsize blob_size = 0;
  const guint8 *blob = g_bytes_get_data (sealed, &blob_size);
  const gsize min_size = HEADER_SIZE + 2 + ELAN_TOUCH_PIXELS * sizeof (float) +
                         crypto_aead_xchacha20poly1305_ietf_ABYTES;
  const gsize max_size = HEADER_SIZE + 2 + ELAN_TOUCH_MAX_VIEWS * ELAN_TOUCH_PIXELS * sizeof (float) +
                         crypto_aead_xchacha20poly1305_ietf_ABYTES;
  if (blob_size < min_size || blob_size > max_size || memcmp (blob, MAGIC, MAGIC_SIZE) != 0)
    return fail_invalid (error, "Invalid ELAN print format");
  const gsize plain_capacity = blob_size - HEADER_SIZE - crypto_aead_xchacha20poly1305_ietf_ABYTES;
  guint8 *plain = g_malloc (plain_capacity);
  unsigned long long plain_size = 0;
  const int status = crypto_aead_xchacha20poly1305_ietf_decrypt (
      plain, &plain_size, NULL, blob + HEADER_SIZE, blob_size - HEADER_SIZE,
      (const guint8 *) ASSOCIATED_DATA, sizeof (ASSOCIATED_DATA) - 1,
      blob + MAGIC_SIZE, key);
  if (status != 0)
    {
      sodium_memzero (plain, plain_capacity);
      g_free (plain);
      return fail_invalid (error, "ELAN print authentication failed");
    }
  const gsize n = (gsize) plain[0] | ((gsize) plain[1] << 8);
  if (n == 0 || n > ELAN_TOUCH_MAX_VIEWS || plain_size != 2 + n * ELAN_TOUCH_PIXELS * sizeof (float))
    {
      sodium_memzero (plain, plain_capacity);
      g_free (plain);
      return fail_invalid (error, "Invalid ELAN print length");
    }
  float *decoded = g_new (float, n * ELAN_TOUCH_PIXELS);
  for (gsize i = 0; i < n * ELAN_TOUCH_PIXELS; i++)
    {
      guint32 bits;
      memcpy (&bits, plain + 2 + i * sizeof (bits), sizeof (bits));
      bits = GUINT32_FROM_LE (bits);
      memcpy (&decoded[i], &bits, sizeof (bits));
      if (!isfinite (decoded[i]))
        {
          elan_touch_print_clear (decoded, n);
          sodium_memzero (plain, plain_capacity);
          g_free (plain);
          return fail_invalid (error, "Non-finite ELAN print pixel");
        }
    }
  sodium_memzero (plain, plain_capacity);
  g_free (plain);
  *views = decoded;
  *count = n;
  return TRUE;
}
