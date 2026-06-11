#pragma once

#define SPAC_SCHED_TYPE SchedulerType::RoundRobin
#define SPAC_BUFFER_TYPE BufferType::NBuffersPerPort
#define SPAC_HASH_TYPE HashModuleType::FullLookupTable
#define MAX_QUEUE_DEPTH_LOG 3
#define SPAC_DATA_WIDTH 512
#define NUM_PORTS 4
#define SPAC_ENABLE_CMS 1
#define CMS_WIDTH 64
#define CMS_DEPTH 3
#define CMS_ACC 8
#define CMS_BYPASS 4
#define CMS_KEY_NAME "seq"
#define CMS_KEY_WIDTH 5
#define CMS_HAS_FILTER 1
#define CMS_FILTER_FIELD "dst"
#define CMS_FILTER_SOURCE 1
#define CMS_FILTER_OP 5
#define CMS_FILTER_VALUE 7
#define SPAC_ENABLE_TELEMETRY 1
