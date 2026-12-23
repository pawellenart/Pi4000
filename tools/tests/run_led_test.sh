#!/bin/sh
# Pi4000 v1.54: the GPIO LEDs' logic (bm_led.c) on the PC.
set -e
here=$(cd "$(dirname "$0")" && pwd)
w=${TMPDIR:-/tmp}/pi4000-led; mkdir -p "$w"
gcc -O1 -g -Wall -o "$w/led_test" "$here/led_test.c" "$here/../../machine/arm/bm_led.c" -DBM_LED_HOST_TEST 2>&1 | grep -v "warning" || true
"$w/led_test"
