#pragma once

#include "plugin_interface.h"

namespace MorePlayerConfig
{
	static const ConfigEntry CONFIG_ENTRIES[] = {
		{ "General", "Enabled", ConfigValueType::Boolean, "true",
		  "Enable or disable the MorePlayer plugin" },
		{ "General", "MaxPlayers", ConfigValueType::Integer, "8",
		  "Maximum number of players on the server (4 to 16; the game's own limit is 4)" },
	};

	static const ConfigSchema SCHEMA = { CONFIG_ENTRIES, sizeof(CONFIG_ENTRIES) / sizeof(ConfigEntry) };

	inline IPluginSelf* g_cfgSelf = nullptr;

	inline void Initialize(IPluginSelf* self)
	{
		g_cfgSelf = self;
		if (self) self->config->InitializeFromSchema(self, &SCHEMA);
	}

	inline bool IsEnabled()
	{
		return g_cfgSelf ? g_cfgSelf->config->ReadBool(g_cfgSelf, "General", "Enabled", true) : true;
	}

	// Clamped: below 4 the plugin has nothing to do, above 16 nothing has been tested.
	inline int MaxPlayers()
	{
		int n = g_cfgSelf ? g_cfgSelf->config->ReadInt(g_cfgSelf, "General", "MaxPlayers", 8) : 8;
		return n < 4 ? 4 : (n > 16 ? 16 : n);
	}
}
