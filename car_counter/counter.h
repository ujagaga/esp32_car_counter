#pragma once
// Free parking spaces, saved in NVS and shown on the LED strip.
void COUNTER_init();
int COUNTER_free();
int COUNTER_capacity();
// Sets the number of spaces and resets the free count to it.
bool COUNTER_setCapacity(int capacity);
// Adds delta to the free count, clamped to 0..capacity.
void COUNTER_adjust(int delta);
