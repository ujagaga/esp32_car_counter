#pragma once
#include <stdint.h>
void COUNTER_init();
void COUNTER_process();
int COUNTER_free();
int COUNTER_capacity();
bool COUNTER_setCapacity(int value);
void COUNTER_adjust(int delta);
uint32_t COUNTER_color(int index);
bool COUNTER_setColor(int index, uint32_t rgb);
