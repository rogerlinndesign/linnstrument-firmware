#ifndef TTA_H
#define TTA_H

#include <stdbool.h>
#include <stdint.h>

/* Single definition of the sensor grid dimensions, shared by the sketch and
 * tta_adc_fast_vet.c so both translation units size and index tta_led alike. */
#define MAXCOLS 26
#define MAXROWS 8

extern uint8_t LINNMODEL;
extern uint8_t NUMCOLS;

/* C linkage only for the Due build, where the engine is a C file. */
#if defined(__cplusplus) && defined(__SAM3X8E__)
extern "C" {
#endif

#define TTA_PAD_COUNT ((uint16_t)(MAXCOLS * MAXROWS))

/* Application state: one flat LED buffer of 0xRGB, 16 levels for each color. */
extern uint16_t tta_led[TTA_PAD_COUNT];

/*
 * Linear self-walking DMAC tape (adapted from nextgen-linnstrument):
 *
 *   for (;;) {
 *       send(cpu_selected_sensor);   // g_sensor_active.command
 *       send(tape->payload);         // two SPI words
 *       read_adc();                  // latest value -> mailbox
 *       tape = tape->next;           // self-walk via g_walk + patches
 *   }
 *
 * The active TX program is ten work descriptors plus the A/B repair pair;
 * RX has six work descriptors plus its repair pair. LED repetition is
 * literal repeated data pointers (tta_led_tape.h has the order), never repeated
 * descriptors.
 */

/* column_order has the order the columns are lit in and must stay in place. */
bool tta_init(const uint8_t *column_order);
bool tta_start(void);
/* False until tta_start(): the sketch then reads the sensor over the SPI by itself. */
bool tta_running(void);

uint16_t tta_sensor_latest_raw(void);   /* 12-bit, non-inverted */

void tta_led_commit(uint32_t dirty_columns);
void tta_led_set_enabled(bool enabled);
void tta_led_set_low_power(bool enabled);

/* Tagged sensor request API. Token 0 means invalid/no request. Tokens live in
 * a small rolling space (see TTA_SENSOR_TOKEN_MASK in tta_adc_fast_vet.c) so
 * the wrap/reuse path is exercised constantly; callers never wait for a token
 * once they published another request, since only the last one is played. */
uint32_t tta_sensor_request_z(uint16_t pad);
uint32_t tta_sensor_request_x(uint16_t pad);
uint32_t tta_sensor_request_y(uint16_t pad);

/* requested -> acquired (MUX command sent) -> completed (ADC mailbox written) */
bool tta_sensor_wait_acquired_token(uint32_t token);
bool tta_sensor_wait_token(uint32_t token);

#if defined(__cplusplus) && defined(__SAM3X8E__)
}
#endif

#endif /* TTA_H */
