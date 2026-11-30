#pragma once
// Free parking spaces, saved in NVS and shown on the LED strip.
void COUNTER_init();
int COUNTER_free();
int COUNTER_capacity();
// Sets the number of spaces and resets the free count to it.
bool COUNTER_setCapacity(int capacity);
// LED color 0xRRGGBB for 0 = more than 2 free, 1 = 2 or 1 free, 2 = full.
// Set colors are saved; config.h holds the defaults.
uint32_t COUNTER_color(int index);
bool COUNTER_setColor(int index, uint32_t rgb);
// Resets the free count to the capacity once per UTC day (also catches up
// after being off over midnight). Call from loop().
void COUNTER_process();
// Adds delta to the free count, clamped to 0..capacity.
void COUNTER_adjust(int delta);
