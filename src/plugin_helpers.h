#pragma once

#include "plugin_interface.h"

IPluginSelf* GetSelf();

#define LOG_INFO(format, ...)  do { if (auto s = GetSelf()) s->logger->Info (s, format, ##__VA_ARGS__); } while (0)
#define LOG_WARN(format, ...)  do { if (auto s = GetSelf()) s->logger->Warn (s, format, ##__VA_ARGS__); } while (0)
#define LOG_ERROR(format, ...) do { if (auto s = GetSelf()) s->logger->Error(s, format, ##__VA_ARGS__); } while (0)
