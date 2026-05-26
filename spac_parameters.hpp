#pragma once

#define SPAC_SCHED_TYPE SchedulerType::RoundRobin
#define SPAC_BUFFER_TYPE BufferType::NBuffersPerPort
#define SPAC_HASH_TYPE HashModuleType::FullLookupTable
#define MAX_QUEUE_DEPTH_LOG 4
#define SPAC_DATA_WIDTH 1024
#define NUM_PORTS 8
#define SPAC_ENABLE_CMS 1
#define CMS_WIDTH 200
#define CMS_DEPTH 4
#define CMS_ACC 8
#define CMS_BYPASS 4
#define CMS_KEY_NAME "seq"
#define CMS_KEY_WIDTH 5
#define SPAC_ENABLE_HLL 1
#define HLL_INDEX_BITS 9
#define HLL_BYPASS 4
#define SPAC_ENABLE_TELEMETRY 1
