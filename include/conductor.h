#pragma once

#if IS_ENABLED(CONFIG_CONDUCTOR_LEDS)
void conductor_leds_stop(void);
void conductor_leds_start(void);
#else
static inline void conductor_leds_stop(void) {}
static inline void conductor_leds_start(void) {}
#endif
