/* Experimental ELAN touch capture device. LGPL-2.1-or-later. */
#define FP_COMPONENT "elan_touch"
#include "drivers_api.h"
#include "condition.h"
#include "map-store.h"
#include "matcher.h"
#include "sensor.h"
#include <math.h>
#include <sodium.h>
#include <string.h>

#define ELAN_TOUCH_MAP_PATH "/var/lib/elan-touch-native/sensor.maps"
#define ELAN_TOUCH_ENROLL_STAGES 25
#define ELAN_TOUCH_ACCEPT_Z 6.0f
#define ELAN_TOUCH_VERIFY_TOUCHES 3
#define ELAN_TOUCH_PRINT_CONTEXT "elan-touch/native-print/v1"

typedef struct _FpiDeviceElanTouch      FpiDeviceElanTouch;
typedef struct _FpiDeviceElanTouchClass FpiDeviceElanTouchClass;

struct _FpiDeviceElanTouch
{
  FpDevice        parent;
  ElanTouchSensor sensor;
  float          *maps;
  guint8          key[ELAN_TOUCH_KEY_BYTES];
  float          *enroll_views;
  guint           enroll_stage;
  guint           enroll_count;
  float          *verify_views;
  gsize           verify_view_count;
  float          *last_touch;
  guint           verify_attempts;
  guint           capture_retries;
  gboolean        identifying;
  FpPrint        *identify_candidate;
  guint           identify_confirms;
  guint           failed_prompts;
  guint           lockouts;
  gint64          locked_until;
};

struct _FpiDeviceElanTouchClass
{
  FpDeviceClass parent_class;
};

G_DEFINE_TYPE (FpiDeviceElanTouch, fpi_device_elan_touch, FP_TYPE_DEVICE)

static const FpIdEntry elan_touch_id_table[] = {
  { .vid = 0x04f3, .pid = 0x0c4f },
  { .vid = 0, .pid = 0 }
};

static void
elan_touch_open (FpDevice *device)
{
  FpiDeviceElanTouch *self = (FpiDeviceElanTouch *) device;

  g_autoptr(GError) error = NULL;
  if (!elan_touch_sensor_init (&self->sensor, fpi_device_get_usb_device (device), &error))
    {
      fpi_device_open_complete (device, g_steal_pointer (&error));
      return;
    }
  if (g_file_test (ELAN_TOUCH_MAP_PATH, G_FILE_TEST_EXISTS))
    {
      gchar *contents = NULL;
      gsize length = 0;
      if (!elan_touch_load_credential (self->key, &error) ||
          !g_file_get_contents (ELAN_TOUCH_MAP_PATH, &contents, &length, &error))
        goto fail;
      g_autoptr(GBytes) sealed = g_bytes_new_take (contents, length);
      if (!elan_touch_maps_open (sealed, self->key, &self->maps, &error))
        goto fail;
      guint8 print_key[ELAN_TOUCH_KEY_BYTES];
      if (crypto_generichash (print_key, sizeof (print_key),
                              (const guint8 *) ELAN_TOUCH_PRINT_CONTEXT,
                              sizeof (ELAN_TOUCH_PRINT_CONTEXT) - 1,
                              self->key, sizeof (self->key)) != 0)
        {
          g_set_error_literal (&error, FP_DEVICE_ERROR, FP_DEVICE_ERROR_GENERAL,
                               "Cannot derive ELAN print key");
          goto fail;
        }
      sodium_memzero (self->key, sizeof (self->key));
      memcpy (self->key, print_key, sizeof (self->key));
      sodium_memzero (print_key, sizeof (print_key));
    }
  fpi_device_open_complete (device, NULL);
  return;
fail:
  elan_touch_sensor_release (&self->sensor);
  elan_touch_print_clear (self->maps, ELAN_TOUCH_MAP_COUNT);
  self->maps = NULL;
  sodium_memzero (self->key, sizeof (self->key));
  fpi_device_open_complete (device, g_steal_pointer (&error));
}

static void
elan_touch_close (FpDevice *device)
{
  FpiDeviceElanTouch *self = (FpiDeviceElanTouch *) device;

  elan_touch_sensor_release (&self->sensor);
  elan_touch_print_clear (self->maps, ELAN_TOUCH_MAP_COUNT);
  self->maps = NULL;
  elan_touch_print_clear (self->enroll_views, ELAN_TOUCH_ENROLL_STAGES);
  self->enroll_views = NULL;
  elan_touch_print_clear (self->verify_views, self->verify_view_count);
  self->verify_views = NULL;
  self->verify_view_count = 0;
  elan_touch_print_clear (self->last_touch, 1);
  self->last_touch = NULL;
  self->enroll_stage = 0;
  self->enroll_count = 0;
  self->verify_attempts = 0;
  self->capture_retries = 0;
  self->identifying = FALSE;
  self->identify_candidate = NULL;
  self->identify_confirms = 0;
  sodium_memzero (self->key, sizeof (self->key));
  fpi_device_close_complete (device, NULL);
}

static void
clear_image (gpointer data)
{
  if (data)
    {
      sodium_memzero (data, ELAN_TOUCH_PIXELS * sizeof (float));
      g_free (data);
    }
}

static void
capture_worker (GTask *task, gpointer source, gpointer task_data,
                GCancellable *cancel)
{
  FpiDeviceElanTouch *self = source;
  guint16 frame[80 * 80];
  float background[80 * 80] = { 0 };
  float gain[80 * 80];
  float *image = NULL;
  ElanTouchCondition *condition = NULL;

  g_autoptr(GError) error = NULL;
  const gint64 deadline = g_get_monotonic_time () + 20 * G_USEC_PER_SEC;
  gboolean present = FALSE;
  (void) task_data;

  guint clear = 0;
  const gint64 lift_deadline = g_get_monotonic_time () + 10 * G_USEC_PER_SEC;
  while (clear < 2 && g_get_monotonic_time () < lift_deadline)
    {
      if (!elan_touch_sensor_finger (&self->sensor, 150, cancel, &present, &error))
        goto fail;
      clear = present ? 0 : clear + 1;
      if (present)
        g_usleep (50000);
    }
  if (clear < 2)
    {
      g_set_error_literal (&error, FP_DEVICE_RETRY, FP_DEVICE_RETRY_REMOVE_FINGER,
                           "Lift finger before capture");
      goto fail;
    }
  for (guint sample = 0; sample < 3; sample++)
    {
      if (!elan_touch_sensor_frame (&self->sensor, frame, cancel, &error))
        goto fail;
      for (gsize i = 0; i < 80 * 80; i++)
        background[i] += (float) frame[i] / 3.0f;
    }
  for (gsize i = 0; i < 80 * 80; i++)
    gain[i] = self->maps ? self->maps[i] : 1.0f;
  condition = elan_touch_condition_new (background, gain);
  if (!condition)
    {
      g_set_error_literal (&error, FP_DEVICE_ERROR, FP_DEVICE_ERROR_GENERAL,
                           "Cannot initialize ELAN touch capture");
      goto fail;
    }
  while (g_get_monotonic_time () < deadline)
    {
      if (!elan_touch_sensor_finger (&self->sensor, 250, cancel, &present, &error))
        goto fail;
      if (present)
        break;
    }
  if (!present)
    {
      g_set_error_literal (&error, G_USB_DEVICE_ERROR, G_USB_DEVICE_ERROR_TIMED_OUT,
                           "No finger placed on ELAN sensor");
      goto fail;
    }
  for (guint sample = 0; sample < 45; sample++)
    {
      if (!elan_touch_sensor_frame (&self->sensor, frame, cancel, &error))
        goto fail;
      const gint state = elan_touch_condition_add (condition, frame);
      if (state < 0)
        {
          g_set_error_literal (&error, FP_DEVICE_ERROR, FP_DEVICE_ERROR_GENERAL,
                               "Cannot condition ELAN touch");
          goto fail;
        }
      if (state == 1)
        break;
      if (!elan_touch_sensor_finger (&self->sensor, 200, cancel, &present, &error))
        goto fail;
      if (!present)
        break;
    }
  image = g_new (float, 80 * 80);
  if (elan_touch_condition_finish (condition, image) != 0)
    {
      g_set_error_literal (&error, FP_DEVICE_RETRY, FP_DEVICE_RETRY_GENERAL,
                           "Finger did not settle on ELAN sensor");
      goto fail;
    }
  elan_touch_condition_free (condition);
  g_task_return_pointer (task, image, clear_image);
  return;
fail:
  elan_touch_condition_free (condition);
  clear_image (image);
  g_task_return_error (task, g_steal_pointer (&error));
}

static void
capture_done (GObject *source, GAsyncResult *res, gpointer user_data)
{
  FpDevice *device = FP_DEVICE (source);

  g_autoptr(GError) error = NULL;
  float *raw = g_task_propagate_pointer (G_TASK (res), &error);
  (void) user_data;
  if (!raw)
    {
      fpi_device_capture_complete (device, NULL, g_steal_pointer (&error));
      return;
    }
  FpImage *image = fp_image_new (80, 80);
  float min = INFINITY, max = -INFINITY;
  for (gsize i = 0; i < 80 * 80; i++)
    {
      min = MIN (min, raw[i]);
      max = MAX (max, raw[i]);
    }
  const float scale = max > min ? 255.0f / (max - min) : 0.0f;
  for (gsize i = 0; i < 80 * 80; i++)
    image->data[i] = (guint8) CLAMP ((raw[i] - min) * scale, 0.0f, 255.0f);
  clear_image (raw);
  fpi_device_capture_complete (device, image, NULL);
}

static void
elan_touch_capture (FpDevice *device)
{
  g_autoptr(GTask) task = g_task_new (device, fpi_device_get_cancellable (device),
                                      capture_done, NULL);
  g_task_run_in_thread (task, capture_worker);
}

static void
start_touch (FpDevice *device, GAsyncReadyCallback callback)
{
  g_autoptr(GTask) task = g_task_new (device, fpi_device_get_cancellable (device),
                                      callback, NULL);
  g_task_run_in_thread (task, capture_worker);
}

static gboolean
seal_print (FpiDeviceElanTouch *self, FpPrint *print, const float *views,
            gsize count, GError **error)
{
  g_autoptr(GBytes) sealed = NULL;
  if (!elan_touch_print_seal (views, count, self->key, &sealed, error))
    return FALSE;
  gsize length = 0;
  const guint8 *bytes = g_bytes_get_data (sealed, &length);
  GVariant *variant = g_variant_new_fixed_array (G_VARIANT_TYPE_BYTE,
                                                 bytes, length, 1);
  fpi_print_set_type (print, FPI_PRINT_RAW);
  g_object_set (print, "fpi-data", variant, NULL);
  return TRUE;
}

static gboolean
open_print (FpiDeviceElanTouch *self, FpPrint *print,
            float **views, gsize *view_count, GError **error)
{
  GVariant *variant = NULL;

  g_object_get (print, "fpi-data", &variant, NULL);
  if (!variant || !g_variant_is_of_type (variant, G_VARIANT_TYPE_BYTESTRING))
    {
      g_clear_pointer (&variant, g_variant_unref);
      g_set_error_literal (error, FP_DEVICE_ERROR, FP_DEVICE_ERROR_DATA_INVALID,
                           "Invalid encrypted ELAN print format");
      return FALSE;
    }
  gsize length = 0;
  const guint8 *bytes = g_variant_get_fixed_array (variant, &length, 1);
  g_autoptr(GBytes) sealed = g_bytes_new (bytes, length);
  g_variant_unref (variant);
  return elan_touch_print_open (sealed, self->key, views, view_count, error);
}

static void enroll_done (GObject      *source,
                         GAsyncResult *res,
                         gpointer      user_data);
static void verify_done (GObject      *source,
                         GAsyncResult *res,
                         gpointer      user_data);

static void
elan_touch_enroll (FpDevice *device)
{
  FpiDeviceElanTouch *self = (FpiDeviceElanTouch *) device;

  if (!self->maps)
    {
      fpi_device_enroll_complete (device, NULL,
                                  fpi_device_error_new_msg (FP_DEVICE_ERROR_NOT_SUPPORTED,
                                                            "ELAN calibration maps are missing"));
      return;
    }
  self->enroll_stage = 0;
  self->enroll_count = 0;
  self->capture_retries = 0;
  self->enroll_views = g_new0 (float, ELAN_TOUCH_ENROLL_STAGES * ELAN_TOUCH_PIXELS);
  start_touch (device, enroll_done);
}

static void
enroll_done (GObject *source, GAsyncResult *res, gpointer user_data)
{
  FpDevice *device = FP_DEVICE (source);
  FpiDeviceElanTouch *self = (FpiDeviceElanTouch *) device;

  g_autoptr(GError) error = NULL;
  float *touch = g_task_propagate_pointer (G_TASK (res), &error);
  (void) user_data;
  if (!touch)
    {
      if (error->domain == FP_DEVICE_RETRY && self->capture_retries++ < 8)
        {
          fpi_device_enroll_progress (device, self->enroll_stage, NULL,
                                      g_steal_pointer (&error));
          start_touch (device, enroll_done);
          return;
        }
      fpi_device_enroll_complete (device, NULL, g_steal_pointer (&error));
      elan_touch_print_clear (self->enroll_views, ELAN_TOUCH_ENROLL_STAGES);
      self->enroll_views = NULL;
      return;
    }
  self->capture_retries = 0;
  gboolean keep = TRUE;
  if (self->enroll_count > 0)
    {
      ElanTouchMatch result;
      if (elan_touch_match (self->enroll_views, self->enroll_count, touch,
                            self->maps + ELAN_TOUCH_PIXELS,
                            self->maps + 2 * ELAN_TOUCH_PIXELS, &result) != 0)
        {
          clear_image (touch);
          fpi_device_enroll_complete (device, NULL,
                                      fpi_device_error_new_msg (FP_DEVICE_ERROR_GENERAL,
                                                                "ELAN enrollment matcher failed"));
          elan_touch_print_clear (self->enroll_views, ELAN_TOUCH_ENROLL_STAGES);
          self->enroll_views = NULL;
          return;
        }
      keep = result.score < ELAN_TOUCH_ACCEPT_Z || result.overlap < 0.85f;
    }
  if (keep)
    {
      memcpy (self->enroll_views + self->enroll_count * ELAN_TOUCH_PIXELS,
              touch, ELAN_TOUCH_PIXELS * sizeof (float));
      self->enroll_count++;
    }
  clear_image (touch);
  self->enroll_stage++;
  FpPrint *print = NULL;
  fpi_device_get_enroll_data (device, &print);
  if (self->enroll_stage == ELAN_TOUCH_ENROLL_STAGES)
    {
      if (self->enroll_count < 8)
        {
          fpi_device_enroll_complete (device, NULL,
                                      fpi_device_error_new_msg (FP_DEVICE_ERROR_DATA_INVALID,
                                                                "Not enough distinct ELAN touches"));
        }
      else if (!seal_print (self, print, self->enroll_views,
                            self->enroll_count, &error))
        {
          fpi_device_enroll_complete (device, NULL, g_steal_pointer (&error));
        }
      else
        {
          fpi_device_enroll_progress (device, self->enroll_stage, print, NULL);
          fpi_device_enroll_complete (device, g_object_ref (print), NULL);
        }
      elan_touch_print_clear (self->enroll_views, ELAN_TOUCH_ENROLL_STAGES);
      self->enroll_views = NULL;
      return;
    }
  fpi_device_enroll_progress (device, self->enroll_stage, NULL, NULL);
  start_touch (device, enroll_done);
}

static void
elan_touch_verify (FpDevice *device)
{
  FpiDeviceElanTouch *self = (FpiDeviceElanTouch *) device;
  const gint64 now = g_get_monotonic_time ();

  if (now < self->locked_until)
    {
      fpi_device_verify_complete (device,
                                  fpi_device_error_new_msg (FP_DEVICE_ERROR_BUSY,
                                                            "ELAN fingerprint cooldown active"));
      return;
    }
  if (!self->maps)
    {
      fpi_device_verify_complete (device,
                                  fpi_device_error_new_msg (FP_DEVICE_ERROR_NOT_SUPPORTED,
                                                            "ELAN calibration maps are missing"));
      return;
    }
  FpPrint *print = NULL;
  fpi_device_get_verify_data (device, &print);
  g_autoptr(GError) error = NULL;
  if (!open_print (self, print, &self->verify_views,
                   &self->verify_view_count, &error))
    {
      fpi_device_verify_complete (device, g_steal_pointer (&error));
      return;
    }
  self->verify_attempts = 0;
  self->capture_retries = 0;
  self->identifying = FALSE;
  start_touch (device, verify_done);
}

static void
elan_touch_identify (FpDevice *device)
{
  FpiDeviceElanTouch *self = (FpiDeviceElanTouch *) device;
  const gint64 now = g_get_monotonic_time ();

  if (now < self->locked_until)
    {
      fpi_device_identify_complete (device,
                                    fpi_device_error_new_msg (FP_DEVICE_ERROR_BUSY,
                                                              "ELAN fingerprint cooldown active"));
      return;
    }
  if (!self->maps)
    {
      fpi_device_identify_complete (device,
                                    fpi_device_error_new_msg (FP_DEVICE_ERROR_NOT_SUPPORTED,
                                                              "ELAN calibration maps are missing"));
      return;
    }
  GPtrArray *prints = NULL;
  fpi_device_get_identify_data (device, &prints);
  if (!prints || prints->len == 0 || prints->len > 10)
    {
      fpi_device_identify_complete (device,
                                    fpi_device_error_new_msg (FP_DEVICE_ERROR_DATA_INVALID,
                                                              "Invalid ELAN print gallery"));
      return;
    }
  self->verify_attempts = 0;
  self->capture_retries = 0;
  self->identifying = TRUE;
  self->identify_candidate = NULL;
  self->identify_confirms = 0;
  start_touch (device, verify_done);
}

static void
finish_verify (FpiDeviceElanTouch *self, FpiMatchResult result,
               FpPrint *matched_print, GError *error)
{
  FpDevice *device = FP_DEVICE (self);

  if (self->identifying)
    {
      if (error && error->domain != FP_DEVICE_RETRY)
        {
          fpi_device_identify_complete (device, error);
        }
      else
        {
          fpi_device_identify_report (device, matched_print, NULL, error);
          fpi_device_identify_complete (device, NULL);
        }
    }
  else if (error && error->domain != FP_DEVICE_RETRY)
    {
      fpi_device_verify_complete (device, error);
    }
  else
    {
      fpi_device_verify_report (device, result, NULL, error);
      fpi_device_verify_complete (device, NULL);
    }
  elan_touch_print_clear (self->verify_views, self->verify_view_count);
  self->verify_views = NULL;
  self->verify_view_count = 0;
  elan_touch_print_clear (self->last_touch, 1);
  self->last_touch = NULL;
  self->identifying = FALSE;
  self->identify_candidate = NULL;
  self->identify_confirms = 0;
}

static void
verify_done (GObject *source, GAsyncResult *res, gpointer user_data)
{
  FpDevice *device = FP_DEVICE (source);
  FpiDeviceElanTouch *self = (FpiDeviceElanTouch *) device;

  g_autoptr(GError) error = NULL;
  float *touch = g_task_propagate_pointer (G_TASK (res), &error);
  (void) user_data;
  if (!touch)
    {
      if (error->domain == FP_DEVICE_RETRY && self->capture_retries++ < 5)
        {
          start_touch (device, verify_done);
          return;
        }
      finish_verify (self, FPI_MATCH_ERROR, NULL, g_steal_pointer (&error));
      return;
    }
  self->capture_retries = 0;
  if (self->last_touch && elan_touch_same_placement (self->last_touch, touch) == 1)
    {
      clear_image (touch);
      start_touch (device, verify_done);
      return;
    }
  elan_touch_print_clear (self->last_touch, 1);
  self->last_touch = touch;
  float best_score = -INFINITY;
  float second_score = -INFINITY;
  FpPrint *best_print = NULL;
  if (self->identifying)
    {
      GPtrArray *prints = NULL;
      fpi_device_get_identify_data (device, &prints);
      for (guint i = 0; i < prints->len; i++)
        {
          FpPrint *print = g_ptr_array_index (prints, i);
          float *views = NULL;
          gsize count = 0;
          if (!open_print (self, print, &views, &count, &error))
            {
              finish_verify (self, FPI_MATCH_ERROR, NULL, g_steal_pointer (&error));
              return;
            }
          ElanTouchMatch result;
          const int rc = elan_touch_match (views, count, touch,
                                           self->maps + ELAN_TOUCH_PIXELS,
                                           self->maps + 2 * ELAN_TOUCH_PIXELS, &result);
          elan_touch_print_clear (views, count);
          if (rc != 0)
            {
              finish_verify (self, FPI_MATCH_ERROR, NULL,
                             fpi_device_error_new_msg (FP_DEVICE_ERROR_GENERAL,
                                                       "ELAN matcher failed"));
              return;
            }
          if (g_getenv ("ELAN_TOUCH_DIAGNOSTIC_SCORES"))
            g_message ("ELAN identify finger %u score %.3f angle %d overlap %.3f",
                       fp_print_get_finger (print), result.score,
                       result.angle, result.overlap);
          if (result.score > best_score)
            {
              second_score = best_score;
              best_score = result.score;
              best_print = print;
            }
          else if (result.score > second_score)
            {
              second_score = result.score;
            }
        }
    }
  else
    {
      ElanTouchMatch result;
      if (elan_touch_match (self->verify_views, self->verify_view_count,
                            touch, self->maps + ELAN_TOUCH_PIXELS,
                            self->maps + 2 * ELAN_TOUCH_PIXELS, &result) != 0)
        {
          finish_verify (self, FPI_MATCH_ERROR, NULL,
                         fpi_device_error_new_msg (FP_DEVICE_ERROR_GENERAL,
                                                   "ELAN matcher failed"));
          return;
        }
      best_score = result.score;
    }
  if (self->identifying)
    {
      self->verify_attempts++;
      if (best_score >= ELAN_TOUCH_ACCEPT_Z &&
          best_score - second_score >= 2.0f)
        {
          if (self->identify_candidate == best_print)
            {
              self->identify_confirms++;
            }
          else
            {
              self->identify_candidate = best_print;
              self->identify_confirms = 1;
            }
          if (self->identify_confirms >= 2)
            {
              self->failed_prompts = self->lockouts = 0;
              finish_verify (self, FPI_MATCH_SUCCESS, best_print, NULL);
              return;
            }
        }
      /* A weak touch does not invalidate a prior strong placement. Two
       * distinct strong touches must still agree on the same print. */
      if (self->verify_attempts < 3)
        {
          start_touch (device, verify_done);
          return;
        }
    }
  else if (best_score >= ELAN_TOUCH_ACCEPT_Z)
    {
      self->failed_prompts = self->lockouts = 0;
      finish_verify (self, FPI_MATCH_SUCCESS, best_print, NULL);
      return;
    }
  if (!self->identifying && ++self->verify_attempts < ELAN_TOUCH_VERIFY_TOUCHES)
    {
      start_touch (device, verify_done);
      return;
    }
  self->failed_prompts++;
  if (self->failed_prompts >= 8)
    {
      guint seconds = MIN (10u << MIN (self->lockouts, 4u), 160u);
      self->locked_until = g_get_monotonic_time () + (gint64) seconds * G_USEC_PER_SEC;
      self->lockouts++;
      self->failed_prompts = 0;
    }
  finish_verify (self, FPI_MATCH_FAIL, NULL, NULL);
}

static void
fpi_device_elan_touch_init (FpiDeviceElanTouch *self)
{
  (void) self;
}

static void
fpi_device_elan_touch_class_init (FpiDeviceElanTouchClass *klass)
{
  FpDeviceClass *device_class = FP_DEVICE_CLASS (klass);

  device_class->id = "elan_touch";
  device_class->full_name = "ELAN touch fingerprint sensor";
  device_class->type = FP_DEVICE_TYPE_USB;
  device_class->id_table = elan_touch_id_table;
  device_class->scan_type = FP_SCAN_TYPE_PRESS;
  device_class->nr_enroll_stages = ELAN_TOUCH_ENROLL_STAGES;
  device_class->open = elan_touch_open;
  device_class->close = elan_touch_close;
  device_class->capture = elan_touch_capture;
  device_class->enroll = elan_touch_enroll;
  device_class->verify = elan_touch_verify;
  device_class->identify = elan_touch_identify;
  fpi_device_class_auto_initialize_features (device_class);
}
