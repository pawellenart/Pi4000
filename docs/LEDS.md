# LEDs in your own case (v1.54)

Pi4000 can light three LEDs on the Pi's GPIO pins – for a case with its own
lights, like an A3000 or A4000 front. Pi 3, 4 and 400; not yet on the Pi 500
(its pins sit behind the RP1 chip).

| LED | lights up |
|---|---|
| Power | while the Amiga runs. **As on the real Amiga** it dims when a program switches the audio filter off (CIA-A, the /LED line) – many games do. Off once F11 → Power off says it is safe. |
| Drives | at every access of the Amiga to its hard disks (HDF images and folders) and the CD drive – like the drive LED on the front of an A3000 / A4000. |
| WLAN | while the Pi's WLAN is connected; goes out for a moment when data moves. |

## Setting it up

Open `amiga/dat/bm-amiga.ini` on the drive **PI4000** and add the GPIO
numbers (BCM numbering, as in `pinout` on Raspberry Pi OS), for example:

```
led_power=10
led_disk=9
led_wlan=11
```

These are header pins 19, 21 and 23, side by side, with a ground at pin 20
and pin 25. Any other free GPIO works too.

Leave out the ones you don't have. Further:

- `led_active_low=on` – for LEDs wired from 3.3 V to the pin (the pin pulls
  them to ground). Default: off – the pin drives the LED to ground.
- `led_power_dim=off` – the power LED stays bright, whatever the filter does.

Allowed are the header's GPIO 2 to 27, except 14 and 15 (the serial port).

**Joystick adapters:** adapters for Commodore/Atari joysticks made for BMC64
(its GPIO Config 1) use GPIO 17, 18, 27, 22, 23 (port 1) and 5, 6, 12, 13, 19
(port 2), and BMC64's menu buttons GPIO 4, 8, 16, 20, 21, 24, 25 and 26. Keep
the LEDs off those pins if such an adapter is on the header - 9, 10 and 11
above are free of all of them (issue #32). With Pi4000's own GPIO joysticks
switched on (`gpiojoy=`, [GPIO_ATARI.md](GPIO_ATARI.md)) an LED on one of their
pins is left off, and the log says so.
The log (`amiga/sys/log.txt`) says at the start which LED sits on which pin,
or why one was left off.

## Wiring

Each LED with a resistor in series, about 330 Ω to 1 kΩ, from the GPIO pin
to a ground pin (or from 3.3 V to the pin with `led_active_low=on`). A GPIO
pin gives only a few milliamperes – no LED without a resistor, and nothing
that needs more than about 8 mA. Don't connect anything to the 5 V pins.

If you used `dtoverlay=gpio-led` lines in `config.txt` under Linux: Pi4000
does not use them, you can leave them in or remove them.
