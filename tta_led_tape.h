#ifndef TTA_LED_TAPE_H
#define TTA_LED_TAPE_H

#include <stdbool.h>
#include <stdint.h>

/*
 * The order in which the DMA engine plays the LED records, apart from the
 * hardware so that the desktop tests can walk it.
 *
 * Each column has a block of slots:
 *
 *     [gap] [phases of data, each twice as long as the one before]
 *
 * The gap addresses the column with all its rows off.  A column's driver is slow
 * to let go on older LED boards, so that the next column's colors would show in
 * it faintly without it.
 *
 * Phase p lasts 2^p slots and shows bit p of each level, which makes 16 levels.
 */

#define TTA_LED_PHASES                  4u
#define TTA_LED_LEVEL_MAX               15u
#define TTA_LED_GAP                     2u

#define TTA_TAPE_SLOTS                  (TTA_LED_GAP + TTA_LED_LEVEL_MAX)
#define TTA_TAPE_DARK                   0xffu

/* The phase a slot shows, or TTA_TAPE_DARK. */
static inline uint8_t
tta_tape_slot_phase(uint16_t slot)
{
    if (slot < TTA_LED_GAP)
        return TTA_TAPE_DARK;
    const uint16_t n = (uint16_t)(slot - TTA_LED_GAP + 1u);
    return n >= 8u ? 3u : n >= 4u ? 2u : n >= 2u ? 1u : 0u;
}

/* A repeat of the record before it: the LEDs already show it, so they stay on
 * and get nothing. */
static inline bool
tta_tape_slot_holds(uint16_t slot)
{
    const uint16_t n = (uint16_t)(slot - TTA_LED_GAP + 1u);
    return slot >= TTA_LED_GAP && (n & (n - 1u)) != 0u;
}

#endif /* TTA_LED_TAPE_H */
