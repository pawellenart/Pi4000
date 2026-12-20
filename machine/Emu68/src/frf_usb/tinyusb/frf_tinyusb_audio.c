/* SPDX-License-Identifier: GPL-2.0-only
 * 2W_Amiga: the Amiga's sound on a USB sound card, Pi 3 / Zero 2 W - TinyUSB's
 * audio host over the DWC2. The Pi 4 does the same in bm_xhci.c (ua_*); both
 * take the mix from aga_hdmi.c's USB ring, which fills at the HDMI rate
 * (aga_usb_audio_rate) also while HDMI itself plays nothing (feed_begin's
 * usb_only: a composite TV has no HDMI).
 *
 * The card: the first 16-bit stereo playback stream at 44.1 or 48 kHz, 44.1
 * first. Behind a high-speed hub a full-speed card is reached through split
 * transactions, and hcd_dwc2 sends an isochronous packet as ONE start-split
 * (xact_pos ALL), which carries at most 188 bytes: 44.1 kHz is 176-184 bytes a
 * frame, 48 kHz 192 and more. Plugged straight into the Pi there is no split.
 *
 * Runs in the USB loop on CPU1 (frf_tinyusb_host_main), the TinyUSB task's own
 * context. The stream FIFO (CFG_TUH_AUDIO_STREAM_BUFSIZE) is topped up from the
 * ring whenever 32 frames fit; the device empties it at its clock, so the ring
 * holds the drift: kept near 12 ms by taking 0.2 % faster or slower. */
#include <stdint.h>
#include "tusb.h"
#include "class/audio/audio_host.h"

extern void kprintf(const char *format, ...);
extern uint32_t tusb_time_millis_api(void);
extern volatile int aga_usb_audio_present;
extern void aga_usb_audio_run(int on);
extern uint32_t aga_usb_audio_rate(void), aga_usb_audio_fill(void);
extern uint32_t aga_usb_audio_take(int16_t *d, uint32_t n);
extern int bm_osd_audio_usb(void);

#define UA_CHUNK      128u          /* frames written at most per round */
#define UA_MIN_ROOM   32u           /* frames free before topping up */
#define UA_MAX_STARTS 20u           /* a card that keeps failing is left alone */

static struct {
    int mounted;                    /* a playback stream is configured */
    int on;                         /* the mix runs into the ring for us */
    int starting, running;          /* tuh_audio_start sent / completed */
    int primed;                     /* the ring had its 12 ms once */
    uint8_t idx, stream;
    uint32_t rate;                  /* the card's */
    uint32_t ph;                    /* resampling phase, 16.16 */
    int16_t last[2], nxt[2];
    uint32_t starts, under, fails, frames, retry_at;
    uint32_t sent, sent_bytes, next_report;   /* packets the card took (playback_cb) */
    volatile int ctl;               /* unmute / volume after the start: CTL_* */
    int32_t peak;                   /* loudest sample sent since the last report: 0 = silence went out */
} ua;

/* Windows and Linux unmute a sound card and set its volume when it comes;
   cards may start muted or at the bottom of the scale (a PCM2902 took every
   packet and stayed silent). Done once per start, one control request at a
   time: CTL_MUTE -> wait -> CTL_VOLUME -> wait -> CTL_DONE. */
enum { CTL_DONE, CTL_MUTE, CTL_MUTE_WAIT, CTL_VOLUME, CTL_VOLUME_WAIT };
static void ctl_mute_done(tuh_xfer_t *x)
{
    kprintf("[USB-AUDIO] unmute: result %d\n", (int)x->result);
    ua.ctl = CTL_VOLUME;
}
static void ctl_volume_done(tuh_xfer_t *x)
{
    kprintf("[USB-AUDIO] volume: result %d\n", (int)x->result);
    ua.ctl = CTL_DONE;
}
static void ctl_step(void)
{
    if (ua.ctl == CTL_MUTE) {
        if (!tuh_audio_mute_supported(ua.idx, ua.stream)) {
            kprintf("[USB-AUDIO] card has no mute control\n");
            ua.ctl = CTL_VOLUME;
        } else if (tuh_audio_mute_set(ua.idx, ua.stream, false, ctl_mute_done, 0)) {
            ua.ctl = CTL_MUTE_WAIT;
        }
    } else if (ua.ctl == CTL_VOLUME) {
        tuh_audio_volume_range_t r;
        if (!tuh_audio_volume_range_get(ua.idx, ua.stream, &r)) {
            kprintf("[USB-AUDIO] card has no volume control\n");
            ua.ctl = CTL_DONE;
            return;
        }
        int16_t v = 0;                                   /* 0 dB, in 1/256 dB */
        if (v > r.max) v = r.max;
        if (v < r.min) v = r.min;
        if (tuh_audio_volume_set(ua.idx, ua.stream, TUH_AUDIO_CHANNEL_MASTER, v, ctl_volume_done, 0)) {
            kprintf("[USB-AUDIO] volume range %d..%d /256 dB, setting %d\n", r.min, r.max, v);
            ua.ctl = CTL_VOLUME_WAIT;
        }
    }
}

/* TinyUSB: after every isochronous OUT transfer that went through */
void tuh_audio_playback_cb(uint8_t idx, uint8_t stream_idx, uint16_t xferred_bytes)
{
    if (!ua.mounted || idx != ua.idx || stream_idx != ua.stream) return;
    ua.sent++;
    ua.sent_bytes += xferred_bytes;
}

void tuh_audio_mount_cb(uint8_t idx)
{
    if (ua.mounted) return;
    int bs = -1, bc = -1;
    uint32_t br = 0;
    uint8_t ns = tuh_audio_stream_count(idx);
    for (uint8_t s = 0; s < ns; s++) {
        if (!tuh_audio_stream_exists(idx, s) || tuh_audio_stream_direction(idx, s) != TUH_AUDIO_STREAM_PLAYBACK)
            continue;
        uint8_t nc = tuh_audio_config_count(idx, s);
        for (uint8_t c = 0; c < nc; c++) {
            tuh_audio_stream_config_t k;
            if (!tuh_audio_config_get(idx, s, c, &k)) continue;
            if (k.format != TUH_AUDIO_FORMAT_S16_LE || k.channels != 2) continue;
            if (k.sample_rate != 44100 && k.sample_rate != 48000) continue;
            if (bs < 0 || (k.sample_rate == 44100 && br != 44100)) { bs = s; bc = c; br = k.sample_rate; }
        }
    }
    if (bs < 0) {
        kprintf("[USB-AUDIO] card %u: no 16-bit stereo 44.1/48 kHz playback - not used\n", idx);
        return;
    }
    if (!tuh_audio_configure(idx, (uint8_t)bs, (uint8_t)bc)) {
        kprintf("[USB-AUDIO] card %u: configure failed\n", idx);
        return;
    }
    ua.idx = idx; ua.stream = (uint8_t)bs; ua.rate = br;
    ua.on = ua.starting = ua.running = ua.primed = 0;
    ua.starts = ua.under = ua.fails = ua.frames = 0;
    ua.sent = ua.sent_bytes = ua.next_report = 0;
    ua.ctl = CTL_DONE; ua.peak = 0;
    ua.retry_at = tusb_time_millis_api();
    ua.mounted = 1;
    aga_usb_audio_present = 1;
    kprintf("[USB-AUDIO] sound card ready: stream %d, %u Hz, 16 bit stereo\n", bs, br);
}

void tuh_audio_umount_cb(uint8_t idx)
{
    if (!ua.mounted || idx != ua.idx) return;
    aga_usb_audio_present = 0;
    if (ua.on) aga_usb_audio_run(0);
    kprintf("[USB-AUDIO] sound card removed (%u frames, %u short, %u failed)\n", ua.frames, ua.under, ua.fails);
    ua.mounted = ua.on = ua.starting = ua.running = 0;
}

void tuh_audio_event_cb(uint8_t idx, uint8_t stream_idx, tuh_audio_event_t event, tusb_xfer_result_t result)
{
    if (!ua.mounted || idx != ua.idx || stream_idx != ua.stream) return;
    if (event == TUH_AUDIO_EVENT_START_COMPLETE) {
        ua.starting = 0;
        ua.running = result == XFER_RESULT_SUCCESS;
        if (!ua.running) { ua.fails++; ua.retry_at = tusb_time_millis_api() + 500u; }
        else ua.ctl = CTL_MUTE;
        kprintf("[USB-AUDIO] start %s (result %d)\n", ua.running ? "ok" : "failed", (int)result);
    } else if (event == TUH_AUDIO_EVENT_STOP_COMPLETE) {
        ua.starting = ua.running = 0;
    } else if (event == TUH_AUDIO_EVENT_XFER_FAILED) {
        /* the driver has stopped the stream: start it again in a while */
        ua.starting = ua.running = 0;
        ua.fails++;
        ua.retry_at = tusb_time_millis_api() + 500u;
        if (ua.fails <= 4) kprintf("[USB-AUDIO] transfer failed (%d) - restarting\n", (int)result);
    }
}

/* one frame of the ring at the card's rate, linear between the two around it */
static void put_frames(uint8_t *b, uint32_t n, uint32_t step)
{
    for (uint32_t i = 0; i < n; i++) {
        while (ua.ph >= 0x10000u) {
            int16_t f[2] = { 0, 0 };
            if (!aga_usb_audio_take(f, 1)) ua.under++;
            ua.last[0] = ua.nxt[0]; ua.last[1] = ua.nxt[1];
            ua.nxt[0] = f[0]; ua.nxt[1] = f[1];
            ua.ph -= 0x10000u;
        }
        int64_t w = (int64_t)ua.ph;     /* 64 bit: a full-scale step times w passes 2^31 */
        int32_t l = ua.last[0] + (int32_t)(((int64_t)(ua.nxt[0] - ua.last[0]) * w) >> 16);
        int32_t r = ua.last[1] + (int32_t)(((int64_t)(ua.nxt[1] - ua.last[1]) * w) >> 16);
        int32_t al = l < 0 ? -l : l, ar = r < 0 ? -r : r;
        if (al > ua.peak) ua.peak = al;
        if (ar > ua.peak) ua.peak = ar;
        b[4 * i]     = (uint8_t)l; b[4 * i + 1] = (uint8_t)((uint32_t)l >> 8);   /* S16_LE whatever our order */
        b[4 * i + 2] = (uint8_t)r; b[4 * i + 3] = (uint8_t)((uint32_t)r >> 8);
        ua.ph += step;
    }
}

void frf_tinyusb_audio_task(void)
{
    if (!ua.mounted) return;
    int want = bm_osd_audio_usb();
    if (want && !ua.on) {
        aga_usb_audio_run(1);
        ua.on = 1; ua.primed = 0; ua.ph = 0x10000u;
        ua.last[0] = ua.last[1] = ua.nxt[0] = ua.nxt[1] = 0;
        kprintf("[USB-AUDIO] on\n");
    } else if (!want && ua.on) {
        aga_usb_audio_run(0);
        ua.on = 0;
        if (ua.running || ua.starting) tuh_audio_stop(ua.idx, ua.stream);
        kprintf("[USB-AUDIO] off (%u frames, %u short)\n", ua.frames, ua.under);
        return;
    }
    if (!ua.on) return;

    if (!ua.running) {
        uint32_t now = tusb_time_millis_api();
        if (!ua.starting && (int32_t)(now - ua.retry_at) >= 0 && ua.starts < UA_MAX_STARTS) {
            ua.starts++;
            if (tuh_audio_start(ua.idx, ua.stream)) ua.starting = 1;
            else ua.retry_at = now + 500u;
            if (ua.starts == UA_MAX_STARTS) kprintf("[USB-AUDIO] %u starts - giving up on this card\n", ua.starts);
        }
        return;
    }

    if (ua.ctl == CTL_MUTE || ua.ctl == CTL_VOLUME) ctl_step();
    uint32_t in_rate = aga_usb_audio_rate();
    uint32_t target = in_rate * 12u / 1000u, slack = in_rate / 250u;
    uint32_t fill = aga_usb_audio_fill();
    {   /* every 5 s for the first minute, then every minute: is sound getting through? */
        uint32_t now = tusb_time_millis_api();
        if (!ua.next_report) ua.next_report = now + 5000u;
        if ((int32_t)(now - ua.next_report) >= 0) {
            ua.next_report = now + (ua.frames < ua.rate * 60u ? 5000u : 60000u);
            kprintf("[USB-AUDIO] written %u frames, card took %u packets (%u bytes), ring %u of %u Hz, short %u, failed %u, peak %d of 32767\n",
                    ua.frames, ua.sent, ua.sent_bytes, fill, in_rate, ua.under, ua.fails, (int)ua.peak);
            ua.peak = 0;
        }
    }
    if (!ua.primed) {
        if (fill < target) return;
        ua.primed = 1;
    }
    uint32_t room = tuh_audio_write_available(ua.idx, ua.stream);
    if (room < UA_MIN_ROOM) return;
    if (room > UA_CHUNK) room = UA_CHUNK;
    uint32_t step = (uint32_t)(((uint64_t)in_rate << 16) / ua.rate);
    if (fill > target + slack)      step += step / 500u;
    else if (fill + slack < target) step -= step / 500u;
    static uint8_t buf[UA_CHUNK * 4u] __attribute__((aligned(64)));
    put_frames(buf, room, step);
    ua.frames += tuh_audio_write(ua.idx, ua.stream, buf, room);
}
