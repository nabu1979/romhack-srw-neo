/* SPU primitives for the SRW-NEW arrange streamer.
 *
 * Register map and transfer discipline follow the F/F-Final Route A
 * resident (romhack-srwf-rebuild driver/route_a/route_a_spu.c), whose
 * halfword indices were corrected on 2026-12-12: the SPU common
 * registers live at 0x1f801d88.., reached as halfword indices
 * 0x0c4.. from the SPU base 0x1f801c00.
 *
 * CPU writes only (the F default; the DMA path stays out).
 */
#ifndef ARRANGE_SPU_H
#define ARRANGE_SPU_H

#include <stdint.h>

struct arrange_spu {
    volatile uint16_t *spu; /* 0x1f801c00 */
    uint32_t poll_limit;
    uint32_t stat_timeouts;
};

void asp_init(struct arrange_spu *s);
void asp_voice_setup(struct arrange_spu *s, unsigned voice,
                     uint32_t ring_addr, uint16_t pitch,
                     uint16_t vol_left, uint16_t vol_right);
void asp_voice_volume(struct arrange_spu *s, unsigned voice,
                      uint16_t vol_left, uint16_t vol_right);
void asp_key_on(struct arrange_spu *s, uint32_t voice_mask);
void asp_key_off(struct arrange_spu *s, uint32_t voice_mask);
void asp_clear_masks(struct arrange_spu *s, uint32_t voice_mask);
int asp_write(struct arrange_spu *s, uint32_t spu_addr,
              const uint8_t *data, uint32_t bytes);
void asp_irq_arm(struct arrange_spu *s, uint32_t spu_addr);
int asp_irq_pending(struct arrange_spu *s);
void asp_irq_ack(struct arrange_spu *s);

#endif
