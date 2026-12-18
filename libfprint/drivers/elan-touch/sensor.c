/* ELAN 04f3:0c4f USB touch sensor protocol. LGPL-2.1-or-later. */
#include "sensor.h"
#include <string.h>

#define CMD_OUT 0x01
#define CMD_IN 0x83
#define IMAGE_IN 0x82

static gboolean
transfer_exact (ElanTouchSensor *sensor, guint8 endpoint, guint8 *bytes, gsize length,
                guint timeout_ms, GCancellable *cancel, GError **error)
{
  gsize actual = 0;

  if (!g_usb_device_bulk_transfer (sensor->usb, endpoint, bytes, length, &actual,
                                   timeout_ms, cancel, error))
    return FALSE;
  if (actual != length)
    {
      g_set_error (error, G_USB_DEVICE_ERROR, G_USB_DEVICE_ERROR_IO,
                   "Short ELAN transfer on endpoint 0x%02x", endpoint);
      return FALSE;
    }
  return TRUE;
}

static gboolean
command (ElanTouchSensor *sensor, const guint8 bytes[2], guint8 endpoint,
         guint8 *response, gsize length, guint timeout_ms,
         GCancellable *cancel, GError **error)
{
  guint8 outgoing[2] = { bytes[0], bytes[1] };

  if (!transfer_exact (sensor, CMD_OUT, outgoing, 2, 2000, cancel, error))
    return FALSE;
  return !length || transfer_exact (sensor, endpoint, response, length,
                                    timeout_ms, cancel, error);
}

static void
drain_endpoint (ElanTouchSensor *sensor, guint8 endpoint, gsize length)
{
  g_autofree guint8 *buffer = g_malloc (length);

  for (guint attempt = 0; attempt < 8; attempt++)
    {
      gsize actual = 0;
      g_autoptr(GError) error = NULL;
      if (!g_usb_device_bulk_transfer (sensor->usb, endpoint, buffer, length,
                                       &actual, 5, NULL, &error))
        break;
    }
}

static gboolean
calibrate (ElanTouchSensor *sensor, GCancellable *cancel, GError **error)
{
  const guint8 status_cmd[2] = { 0x40, 0x23 };
  const gint64 deadline = g_get_monotonic_time () + 6 * G_USEC_PER_SEC;
  gboolean busy = FALSE;

  while (g_get_monotonic_time () < deadline)
    {
      guint8 status = 0;
      if (!command (sensor, status_cmd, CMD_IN, &status, 1, 2000, cancel, error))
        return FALSE;
      busy |= status == 0x01;
      if (busy && status == 0x03)
        return TRUE;
      if (cancel && g_cancellable_set_error_if_cancelled (cancel, error))
        return FALSE;
      g_usleep (50000);
    }
  g_set_error_literal (error, G_USB_DEVICE_ERROR, G_USB_DEVICE_ERROR_TIMED_OUT,
                       "ELAN calibration timed out");
  return FALSE;
}

gboolean
elan_touch_sensor_init (ElanTouchSensor *sensor, GUsbDevice *usb, GError **error)
{
  const guint8 firmware_cmd[2] = { 0x40, 0x19 };
  const guint8 dimensions_cmd[2] = { 0x00, 0x0c };
  const guint8 activate_cmd[2] = { 0x40, 0x2a };
  const guint8 led_cmd[2] = { 0x40, 0x31 };
  guint8 firmware[2], dimensions[4], reply[2];

  if (!sensor || !G_USB_IS_DEVICE (usb))
    {
      g_set_error_literal (error, G_USB_DEVICE_ERROR, G_USB_DEVICE_ERROR_FAILED,
                           "Invalid ELAN sensor handle");
      return FALSE;
    }
  memset (sensor, 0, sizeof (*sensor));
  sensor->usb = usb;
  if (!g_usb_device_claim_interface (usb, 0, G_USB_DEVICE_CLAIM_INTERFACE_NONE, error))
    return FALSE;
  sensor->claimed = TRUE;
  drain_endpoint (sensor, CMD_IN, 64);
  drain_endpoint (sensor, IMAGE_IN, 12800);
  if (!command (sensor, firmware_cmd, CMD_IN, firmware, sizeof (firmware), 2000, NULL, error) ||
      !command (sensor, dimensions_cmd, CMD_IN, dimensions, sizeof (dimensions), 2000, NULL, error))
    goto fail;
  sensor->firmware = (guint16) ((firmware[0] << 8) | firmware[1]);
  if (dimensions[0] != 79 || dimensions[2] != 79)
    {
      g_set_error (error, G_USB_DEVICE_ERROR, G_USB_DEVICE_ERROR_NOT_SUPPORTED,
                   "ELAN sensor geometry %ux%u is unsupported",
                   dimensions[0] + 1, dimensions[2] + 1);
      goto fail;
    }
  if (!command (sensor, activate_cmd, CMD_IN, reply, sizeof (reply), 2000, NULL, error) ||
      !command (sensor, led_cmd, CMD_IN, NULL, 0, 2000, NULL, error))
    goto fail;
  return TRUE;
fail:
  elan_touch_sensor_release (sensor);
  return FALSE;
}

void
elan_touch_sensor_release (ElanTouchSensor *sensor)
{
  if (!sensor || !sensor->claimed)
    return;
  const guint8 stop_cmd[2] = { 0x00, 0x0b };
  command (sensor, stop_cmd, CMD_IN, NULL, 0, 2000, NULL, NULL);
  g_usb_device_release_interface (sensor->usb, 0, G_USB_DEVICE_CLAIM_INTERFACE_NONE, NULL);
  sensor->claimed = FALSE;
  sensor->usb = NULL;
}

gboolean
elan_touch_sensor_finger (ElanTouchSensor *sensor, guint timeout_ms,
                          GCancellable *cancel, gboolean *present, GError **error)
{
  const guint8 prescan_cmd[2] = { 0x40, 0x3f };
  guint8 code = 0;

  g_autoptr(GError) local_error = NULL;
  if (!sensor || !sensor->claimed || !present)
    {
      g_set_error_literal (error, G_USB_DEVICE_ERROR, G_USB_DEVICE_ERROR_FAILED,
                           "ELAN sensor is not ready");
      return FALSE;
    }
  if (!command (sensor, prescan_cmd, CMD_IN, NULL, 0, 2000, cancel, error))
    return FALSE;
  if (!transfer_exact (sensor, CMD_IN, &code, 1, timeout_ms, cancel, &local_error))
    {
      if (g_error_matches (local_error, G_USB_DEVICE_ERROR, G_USB_DEVICE_ERROR_TIMED_OUT))
        {
          *present = FALSE;
          return TRUE;
        }
      g_propagate_error (error, g_steal_pointer (&local_error));
      return FALSE;
    }
  if (code == 0xff)
    {
      if (!calibrate (sensor, cancel, error))
        return FALSE;
      *present = FALSE;
      return TRUE;
    }
  *present = code == 0x55;
  return TRUE;
}

gboolean
elan_touch_sensor_frame (ElanTouchSensor *sensor, guint16 frame[80 * 80],
                         GCancellable *cancel, GError **error)
{
  const guint8 image_cmd[2] = { 0x00, 0x09 };
  guint8 bytes[80 * 80 * 2];

  if (!sensor || !sensor->claimed || !frame)
    {
      g_set_error_literal (error, G_USB_DEVICE_ERROR, G_USB_DEVICE_ERROR_FAILED,
                           "ELAN sensor is not ready");
      return FALSE;
    }
  if (!command (sensor, image_cmd, IMAGE_IN, bytes, sizeof (bytes), 3000, cancel, error))
    return FALSE;
  for (gsize i = 0; i < 80 * 80; i++)
    frame[i] = (guint16) (bytes[i * 2] | (bytes[i * 2 + 1] << 8));
  return TRUE;
}
