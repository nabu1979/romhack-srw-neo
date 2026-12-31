#include "arrange_spu.h"

/* Halfword indices from SPU base 0x1f801c00: (addr - base) / 2.
 * Same values as the F Route A resident after its 2026-12-12 fix. */
#define R_KON_LO 0x0c4u   /* 0x1f801d88 */
#define R_KOF_LO 0x0c6u   /* 0x1f801d8c */
#define R_PMON_LO 0x0c8u  /* 0x1f801d90 */
#define R_NON_LO 0x0cau   /* 0x1f801d94 */
#define R_EON_LO 0x0ccu   /* 0x1f801d98 */
#define R_IRQA 0x0d2u     /* 0x1f801da4 */
#define R_TADDR 0x0d3u    /* 0x1f801da6 */
#define R_TDATA 0x0d4u    /* 0x1f801da8 */
#define R_SPUCNT 0x0d5u   /* 0x1f801daa */
#define R_SPUSTAT 0x0d7u  /* 0x1f801dae */

#define SPUCNT_MODE_MASK 0x0030u
#define SPUCNT_MODE_MANUAL 0x0010u /* transfer mode 1: CPU write */
#define SPUSTAT_BUSY 0x0400u       /* bit10; bounded poll */
/* SPUCNT bit 6 is the IRQ9 enable/acknowledge bit (PSX-SPX;
 * the F Route A resident ships with exactly this, under the
 * name SPUCNT_IRQ9 0x0040).  SPUCNT bit 7 is the REVERB master
 * enable and must be left exactly as the game set it.  The
 * earlier comment here had the two bits swapped, and v23 was
 * built on it: its arm/ack toggled bit 7, so IRQ9 stayed
 * disabled for the whole track and every refill fell to the
 * 40-tick watchdog -- measured on v23 (504 GDB samples over
 * 4334 frames of sound-test playback): 105 refill events,
 * 105 watchdog, 0 IRQ-driven; abs_played advanced at 12.40
 * blocks/frame against the nominal consumption of 26.25, so
 * the ring content was re-heard at ~47% supply and the music
 * crept forward in repeats (the user's report on v23).
 * Separately, the rings stay clear of the native reverb work
 * area [0x68000, 0x80000): on v22 the right ring sat at
 * 0x68000 and was continuously rewritten with smooth
 * PCM-like data while the left ring and the payload stayed
 * intact (stage-3 doc section 9). */
#define SPUCNT_IRQ_ENABLE 0x0040u  /* SPUCNT bit6: IRQ9 enable */
#define SPUSTAT_IRQ9 0x0040u       /* STATX bit6: IRQ9 flag */

void asp_init(struct arrange_spu *s)
{
    s->spu = (volatile uint16_t *)(uintptr_t)0x1f801c00u;
    s->poll_limit = 100000u;
    s->stat_timeouts = 0;
}

void asp_voice_setup(struct arrange_spu *s, unsigned voice,
                     uint32_t ring_addr, uint16_t pitch,
                     uint16_t vol_left, uint16_t vol_right)
{
    volatile uint16_t *v = s->spu + voice * 8u;
    v[0] = vol_left;
    v[1] = vol_right;
    v[2] = pitch;
    v[3] = (uint16_t)(ring_addr >> 3);
    /* Instant attack, maximum sustain, fastest release.  ADSR2
     * release shift is bits 4-0; the F resident learned (TRIAL52)
     * that the slowest release resurrects a keyed-off ring as a
     * repeat behind the next screen, so release shift stays 0. */
    v[4] = 0x00ffu; /* ADSR1 */
    v[5] = 0x0000u; /* ADSR2: release shift 0 */
    v[7] = (uint16_t)(ring_addr >> 3); /* repeat = ring start */
}

void asp_voice_volume(struct arrange_spu *s, unsigned voice,
                      uint16_t vol_left, uint16_t vol_right)
{
    volatile uint16_t *v = s->spu + voice * 8u;
    v[0] = vol_left;
    v[1] = vol_right;
}

static void key_bits(struct arrange_spu *s, unsigned reg_lo,
                     uint32_t mask)
{
    /* Write-only registers: single-mask writes, never read/modify. */
    if (mask & 0xffffu) s->spu[reg_lo] = (uint16_t)mask;
    if (mask & 0xff0000u) s->spu[reg_lo + 1u] = (uint16_t)(mask >> 16);
}

void asp_key_on(struct arrange_spu *s, uint32_t voice_mask)
{
    key_bits(s, R_KON_LO, voice_mask);
}

void asp_key_off(struct arrange_spu *s, uint32_t voice_mask)
{
    key_bits(s, R_KOF_LO, voice_mask);
}

void asp_clear_masks(struct arrange_spu *s, uint32_t voice_mask)
{
    unsigned base;
    for (base = R_PMON_LO; base <= R_EON_LO; base += 2u) {
        s->spu[base] =
            (uint16_t)(s->spu[base] & ~(uint16_t)voice_mask);
        s->spu[base + 1u] =
            (uint16_t)(s->spu[base + 1u] & ~(uint16_t)(voice_mask >> 16));
    }
}

static void wait_stat(struct arrange_spu *s)
{
    uint32_t i;
    for (i = 0; i < s->poll_limit; i++)
        if (!(s->spu[R_SPUSTAT] & SPUSTAT_BUSY)) return;
    s->stat_timeouts++;
}

int asp_write(struct arrange_spu *s, uint32_t spu_addr,
              const uint8_t *data, uint32_t bytes)
{
    uint16_t saved;
    uint32_t i;
    if (!bytes || (bytes & 15u) || (spu_addr & 15u) ||
        spu_addr >= 512u * 1024u || bytes > 512u * 1024u - spu_addr)
        return -1;
    saved = s->spu[R_SPUCNT];
    s->spu[R_TADDR] = (uint16_t)(spu_addr >> 3);
    s->spu[R_SPUCNT] =
        (uint16_t)((saved & ~SPUCNT_MODE_MASK) | SPUCNT_MODE_MANUAL);
    for (i = 0; i < bytes; i += 2u)
        s->spu[R_TDATA] = (uint16_t)(data[i] | ((uint16_t)data[i + 1u] << 8));
    wait_stat(s);
    s->spu[R_SPUCNT] = saved;
    return 0;
}

void asp_irq_arm(struct arrange_spu *s, uint32_t spu_addr)
{
    s->spu[R_IRQA] = (uint16_t)(spu_addr >> 3);
    s->spu[R_SPUCNT] = (uint16_t)(s->spu[R_SPUCNT] | SPUCNT_IRQ_ENABLE);
}

int asp_irq_pending(struct arrange_spu *s)
{
    return (s->spu[R_SPUSTAT] & SPUSTAT_IRQ9) != 0;
}

void asp_irq_ack(struct arrange_spu *s)
{
    /* Acknowledge = drop the IRQ9 enable bit; that clears the
     * SPUSTAT IRQ flag.  The bit stays down until the next
     * asp_irq_arm, which is also how the disarm on the stop
     * path works (same shape as F's ra_spu_irq_ack). */
    s->spu[R_SPUCNT] = (uint16_t)(s->spu[R_SPUCNT] & ~SPUCNT_IRQ_ENABLE);
}
