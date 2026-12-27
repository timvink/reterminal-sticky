#!/bin/sh
# Prints the Sticky's serial port: the one on a USB device from WCH (vendor 0x1A86, the CH343P), so another USB modem
# (a monitor's controls, a phone) is never picked.
ioreg -r -c IOUSBHostDevice -l -w0 |
  awk '/"idVendor" = /{v = $NF} /"IOCalloutDevice" = /{gsub(/"/, "", $NF); if (v == 6790) {print $NF; exit}}'
