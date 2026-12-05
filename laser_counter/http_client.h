#pragma once
#include <stdint.h>
void HTTPC_init();
void HTTPC_process();
bool HTTPC_requestCheck();
bool HTTPC_fwUpdateInProgress();
bool HTTPC_checkPending();
uint32_t HTTPC_foundVersion();
uint32_t HTTPC_invalidVersion();
const char *HTTPC_updateStatus();
