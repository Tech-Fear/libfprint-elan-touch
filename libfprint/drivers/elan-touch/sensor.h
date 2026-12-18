/* ELAN 04f3:0c4f USB touch sensor protocol. LGPL-2.1-or-later. */
#pragma once
#include <gusb.h>

typedef struct
{
  GUsbDevice *usb;
  gboolean    claimed;
  guint16     firmware;
} ElanTouchSensor;

/* The caller opens and closes the GUsbDevice. This helper claims interface 0. */
gboolean elan_touch_sensor_init (ElanTouchSensor *sensor,
                                 GUsbDevice      *usb,
                                 GError         **error);
void elan_touch_sensor_release (ElanTouchSensor *sensor);
gboolean elan_touch_sensor_finger (ElanTouchSensor *sensor,
                                   guint            timeout_ms,
                                   GCancellable    *cancel,
                                   gboolean        *present,
                                   GError         **error);
gboolean elan_touch_sensor_frame (ElanTouchSensor *sensor,
                                  guint16          frame[80 * 80],
                                  GCancellable    *cancel,
                                  GError         **error);
