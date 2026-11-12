#pragma once
#include <stdbool.h>
#ifdef __cplusplus
extern "C" {
#endif
void start_ethernet(void);
bool ethernet_ready(void);
void wait_for_ethernet(void);
#ifdef __cplusplus
}
#endif
