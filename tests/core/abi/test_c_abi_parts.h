
#ifndef TEST_C_ABI_PARTS_H
#define TEST_C_ABI_PARTS_H

#include "ecuio/conditions.h"
#include "ecuio/dump.h"
#include "ecuio/queue.h"
#include "ecuio/obdb.h"
#include "ecuio/recording.h"
#include "ecuio/internal.h"
#include "ecuio/surrogate_protocol.h"
#include "ecuio/j2534_surrogate.h"
#include "ecuio/j2534.h"
#include "ecuio/stream.h"
#include "ecuio/serial.h"
#include "ecuio/plugin.h"
#include "ecuio/vin.h"
#include "ecuio/sim.h"
#include "ecuio/socketcan.h"
#include "ecuio/profile.h"
#include "ecuio/signal_sets.h"
#include "ecuio/signals.h"
#include "ecuio/core.h"
#include "ecuio/version.h"

#include <stddef.h>
#include <stdio.h>
#include <string.h>

#ifdef ECUIO_C_ABI_SHARED
#define INTERNAL(call, value) (value)
#else
#define INTERNAL(call, value) (call)
#endif

int c_abi_conditions(void);
int c_abi_core(void);
int c_abi_signalfile(void);
int c_abi_plugin(void);
int c_abi_diag(void);
int c_abi_recording(void);
int c_abi_exchange(void);
int c_abi_frames(void);
int c_abi_dump(void);
int c_abi_operation(void);

#endif
