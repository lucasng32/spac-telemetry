#pragma once

// Scheduler: Auto
#define SPAC_SCHED_TYPE SchedulerType::RoundRobin
// Buffer Policy: Auto
#define SPAC_BUFFER_TYPE BufferType::NBuffersPerPort
// Hash Policy: Auto
#define SPAC_HASH_TYPE HashModuleType::FullLookupTable
#define MAX_QUEUE_DEPTH_LOG 3
#define SPAC_DATA_WIDTH 512
#define NUM_PORTS 8
#define SPAC_ENABLE_CMS 1
#define CMS_WIDTH 272
#define CMS_DEPTH 3
#define CMS_ACC 8
#define CMS_BYPASS 4
#define CMS_KEY_NAME "seq"
#define CMS_KEY_WIDTH 5
#define CMS_CONDITION_OP GT
#define CMS_CONDITION_THRESHOLD 5000
#define SWITCH_ACTION_FIELD "ecn_flag"
#define SWITCH_ACTION_VALUE 1
#define ENDPOINT_ACTION_THROTTLE_PCT 50
#define SPAC_ENABLE_HLL 1
#define HLL_INDEX_BITS 9
#define HLL_BYPASS 4
#define HLL_KEY_NAME "src"
#define HLL_KEY_WIDTH 5
#define SPAC_ENABLE_TELEMETRY 1
