/**
 * @file    gpu/log.h
 * @brief   Log category for the native renderer.
 */
#pragma once

#include <rex/cvar.h>
#include <rex/logging.h>

// fnxf_xiii (2026-12-28): each of these has a flag of its own (fnxf_xiii_renut_tuning.cpp), all off. log_diagnostics shows them too, but
// it also turns on counting and reports that cost time.
REXCVAR_DECLARE(bool, log_diagnostics);  // sdk/src/system/xobject.cpp
REXCVAR_DECLARE(bool, log_renut_gpu);
REXCVAR_DECLARE(bool, log_flash);
REXCVAR_DECLARE(bool, log_saltynx);
REXCVAR_DECLARE(bool, log_deko3d);
REXCVAR_DECLARE(bool, log_drs);
#define FNXF_LOG_ON(flag) (REXCVAR_GET(flag) || REXCVAR_GET(log_diagnostics))

namespace renut::gpu::log {
inline const rex::LogCategoryId Gpu = rex::RegisterLogCategory("renut_gpu");
}

#define RGPU_TRACE(...) REXLOG_CAT_TRACE(::renut::gpu::log::Gpu, __VA_ARGS__)
#define RGPU_DEBUG(...) REXLOG_CAT_DEBUG(::renut::gpu::log::Gpu, __VA_ARGS__)
// Info with log_renut_gpu; warnings and errors always.
#define RGPU_INFO(...) RGPU_INFO_IF(log_renut_gpu, __VA_ARGS__)
#define RGPU_INFO_IF(flag, ...)                                                                                       \
  do {                                                                                                                \
    if (FNXF_LOG_ON(flag)) REXLOG_CAT_INFO(::renut::gpu::log::Gpu, __VA_ARGS__);                                      \
  } while (0)
#define RGPU_WARN_IF(flag, ...)                                                                                       \
  do {                                                                                                                \
    if (FNXF_LOG_ON(flag)) REXLOG_CAT_WARN(::renut::gpu::log::Gpu, __VA_ARGS__);                                      \
  } while (0)
#define RGPU_WARN(...) REXLOG_CAT_WARN(::renut::gpu::log::Gpu, __VA_ARGS__)
#define RGPU_ERROR(...) REXLOG_CAT_ERROR(::renut::gpu::log::Gpu, __VA_ARGS__)
