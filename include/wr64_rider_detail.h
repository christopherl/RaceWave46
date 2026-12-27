#pragma once
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif
// Called once per rider file, after the native loader has unpacked it at
// file_address and relocated its display lists.
void wr64_rider_detail_loaded(uint8_t* rdram, uint32_t file_address, uint32_t slot);
// Drop references to RDRAM once the runtime has stopped.
void wr64_rider_detail_forget(void);
#ifdef __cplusplus
}
#endif
