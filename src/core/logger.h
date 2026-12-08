#ifndef HBF_CORE_LOGGER_H_
#define HBF_CORE_LOGGER_H_

#include <spdlog/spdlog.h>

#include <memory>

namespace hbf::core {

void InitLogger(int level);
void SetLogLevel(int level);
void ShutdownLogger();

std::shared_ptr<spdlog::logger> GetLogger();

}  // namespace hbf::core

#define HBF_LOG_DEBUG(...)                        \
  do {                                            \
    if (auto logger = ::hbf::core::GetLogger()) { \
      logger->debug(__VA_ARGS__);                 \
    }                                             \
  } while (false)

#define HBF_LOG_INFO(...)                         \
  do {                                            \
    if (auto logger = ::hbf::core::GetLogger()) { \
      logger->info(__VA_ARGS__);                  \
    }                                             \
  } while (false)

#define HBF_LOG_WARN(...)                         \
  do {                                            \
    if (auto logger = ::hbf::core::GetLogger()) { \
      logger->warn(__VA_ARGS__);                  \
    }                                             \
  } while (false)

#define HBF_LOG_ERROR(...)                        \
  do {                                            \
    if (auto logger = ::hbf::core::GetLogger()) { \
      logger->error(__VA_ARGS__);                 \
    }                                             \
  } while (false)

#endif  // HBF_CORE_LOGGER_H_
