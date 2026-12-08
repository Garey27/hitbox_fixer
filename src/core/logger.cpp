#include "core/logger.h"

#include <spdlog/sinks/base_sink.h>

#include <mutex>
#include <string>

#include "core/sdk.h"

namespace hbf::core {

namespace {

const char* LevelColor(spdlog::level::level_enum level) {
  switch (level) {
    case spdlog::level::trace:
    case spdlog::level::debug:
      return "\x1b[36m";  // Cyan
    case spdlog::level::info:
      return "\x1b[32m";  // Green
    case spdlog::level::warn:
      return "\x1b[33m";  // Yellow
    case spdlog::level::err:
    case spdlog::level::critical:
      return "\x1b[31m";  // Red
    default:
      return "\x1b[0m";
  }
}

const char* LevelTag(spdlog::level::level_enum level) {
  switch (level) {
    case spdlog::level::trace:
      return "TRACE";
    case spdlog::level::debug:
      return "DEBUG";
    case spdlog::level::info:
      return "INFO";
    case spdlog::level::warn:
      return "WARN";
    case spdlog::level::err:
      return "ERROR";
    case spdlog::level::critical:
      return "CRIT";
    default:
      return "LOG";
  }
}

class HldsConsoleSink final : public spdlog::sinks::base_sink<std::mutex> {
 protected:
  void sink_it_(const spdlog::details::log_msg& msg) override {
    if (!g_engfuncs.pfnServerPrint) {
      return;
    }

    std::string line;
    line.reserve(msg.payload.size() + 48);
    line.append(LevelColor(msg.level));
    line.append("[HBF] [");
    line.append(LevelTag(msg.level));
    line.append("] ");
    line.append(msg.payload.data(), msg.payload.size());
    line.append("\x1b[0m\n");

    g_engfuncs.pfnServerPrint(line.c_str());
  }

  void flush_() override {}
};

spdlog::level::level_enum MapLogLevel(int level) {
  switch (level) {
    case 0:
      return spdlog::level::off;
    case 1:
      return spdlog::level::debug;
    case 2:
      return spdlog::level::info;
    case 3:
      return spdlog::level::warn;
    case 4:
      return spdlog::level::err;
    default:
      return spdlog::level::info;
  }
}

std::shared_ptr<spdlog::logger> g_logger;

}  // namespace

void InitLogger(int level) {
  auto sink = std::make_shared<HldsConsoleSink>();
  g_logger = std::make_shared<spdlog::logger>("hitbox_fixer", std::move(sink));
  g_logger->set_level(MapLogLevel(level));
  g_logger->flush_on(spdlog::level::warn);
}

void SetLogLevel(int level) {
  if (g_logger) {
    g_logger->set_level(MapLogLevel(level));
  }
}

void ShutdownLogger() {
  g_logger.reset();
}

std::shared_ptr<spdlog::logger> GetLogger() {
  return g_logger;
}

}  // namespace hbf::core
