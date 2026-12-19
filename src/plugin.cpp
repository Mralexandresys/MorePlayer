#include "plugin.h"
#include "plugin_helpers.h"
#include "plugin_config.h"
#include <Engine_classes.hpp>
#include <Chimera_classes.hpp>
#include <plugin_map.h>

#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <string>

static IPluginSelf* g_self = nullptr;
IPluginSelf* GetSelf() { return g_self; }

// Older SDK releases (the CI builds against the latest one) do not define PLUGIN_DECLARED_INTERFACE.
#ifndef PLUGIN_DECLARED_INTERFACE
#define PLUGIN_DECLARED_INTERFACE PLUGIN_INTERFACE_VERSION
#endif

#ifndef MODLOADER_BUILD_TAG
#define MODLOADER_BUILD_TAG "dev"
#endif

// Migrated: the loader may run it on a later game build (the server is on CL 131596, the headers
// are 127004). Game addresses and members come from the loader's map; the one byte patch is
// found by a unique byte pattern and refused when the code looks different.
static PluginInfo s_pluginInfo = {
	"MorePlayer_Plugin",
	MODLOADER_BUILD_TAG,
	"Alexandre Syska",
	"Raises the dedicated server's player limit above 4",
	PLUGIN_DECLARED_INTERFACE,
	PLUGIN_TARGET_SERVER,
	PLUGIN_GAME_BUILT_CL,
	PLUGIN_MAP_MIGRATED
};

// Both game functions or neither: patching PreLogin without the profession fix would let a
// 5th player crash the server.
static PluginMap::Feature s_more{ "more-players", "More than 4 players",
	{ "ACrGameModeBase::PreLogin", "ACrGameModeBase::GetProfessionForNewPlayer" }, { "General.MaxPlayers" } };

// D lives apart: if the member is gone only the advertised slots are lost, not the limit itself.
static PluginMap::Feature s_slots{ "session-slots", "Advertised session slots",
	{ "UCrExperienceDefinition::SessionMaxPlayerCount" }, { "General.MaxPlayers" } };
static auto g_sessionMax = SR_FIELD(int32_t, UCrExperienceDefinition, SessionMaxPlayerCount, 0);

// E: the game keeps one FCrPlayerProfessionState per profession (4), so a 5th player has no slot and is
// sent back to the character screen. Extra (profession, free) slots let several players share one.
struct RawArray { uint8_t* data; int32_t num; int32_t max; };
static PluginMap::Feature s_prof{ "profession-slots", "Extra profession slots",
	{ "ACrGameStateBase::PlayerProfessionStates", "FCrPlayerProfessionState", "UWorld::GameState" }, { "General.MaxPlayers" } };
static auto g_states = SR_FIELD(RawArray, ACrGameStateBase, PlayerProfessionStates, 0);
static auto g_stateSize = SR_SIZE_CHECK(FCrPlayerProfessionState);
static auto g_worldState = SR_FIELD(SDK::AGameStateBase*, UWorld, GameState, 0);

// Diagnostic: lists the player pawns (class BP_PlayerCharacter_C) whenever they change.
static PluginMap::Feature s_diag{ "pawn-diag", "Pawn diagnostic",
	{ "AActor::Owner", "APawn::Controller", "ACrCharacterPlayerBase::Profession" }, {} };
static auto g_owner = SR_FIELD(void*, AActor, Owner, 0);
static auto g_controller = SR_FIELD(void*, APawn, Controller, 0);
static auto g_pawnProf = SR_FIELD(uint8_t, ACrCharacterPlayerBase, Profession, 0);

static uintptr_t g_preLogin = 0;
static uintptr_t g_profession = 0;

// --- B: GetProfessionForNewPlayer divides by the number of free professions (4 at most) ---

using ProfessionFn = uint8_t (*)(void*, void*);
static ProfessionFn g_origProfession = nullptr;
static HookHandle g_professionHook = nullptr;

static uint8_t Hook_GetProfessionForNewPlayer(void* gameMode, void* controller)
{
	static unsigned s_next = 0;
	__try
	{
		uint8_t r = g_origProfession(gameMode, controller);
		// 4 = NONE: the game found no free profession. SetProfession(NONE) is a no-op, the pawn stays skinless.
		if (r > 3) { LOG_INFO("GetProfessionForNewPlayer returned %d, using a duplicate instead", r); r = static_cast<uint8_t>(s_next++ % 4); }
		else LOG_INFO("GetProfessionForNewPlayer -> %d", r);
		return r;
	}
	__except (GetExceptionCode() == EXCEPTION_INT_DIVIDE_BY_ZERO ? EXCEPTION_EXECUTE_HANDLER : EXCEPTION_CONTINUE_SEARCH)
	{
		// All four professions are taken: the game divided by zero. Hand out one anyway.
		// ponytail: the game's two small temp arrays leak per call; count taken professions first if that matters.
		LOG_INFO("GetProfessionForNewPlayer: divide by zero, using a duplicate");
		return static_cast<uint8_t>(s_next++ % 4);
	}
}

// --- A: the literal 4 in PreLogin's `cmp reg, 4 ; jl` ---

static uintptr_t g_limitByte = 0;

// Address of the imm8 of the single `83 F8..FF 04 7C` / `83 F8..FF 04 0F 8C` in the start of PreLogin, else 0.
static uintptr_t FindLimitByte(uintptr_t fn)
{
	constexpr size_t kWindow = 0x200;
	uint8_t code[kWindow];
	if (!g_self->hooks->Memory->Read(fn, code, sizeof(code))) return 0;
	uintptr_t found = 0;
	int count = 0;
	for (size_t i = 0; i + 5 < kWindow; ++i)
	{
		if (code[i] == 0x83 && code[i + 1] >= 0xF8 && code[i + 2] == 0x04 &&
			(code[i + 3] == 0x7C || (code[i + 3] == 0x0F && code[i + 4] == 0x8C)))
		{
			found = fn + i + 2;
			++count;
		}
	}
	if (count != 1)
	{
		LOG_ERROR("PreLogin: %d candidate(s) for the player limit, expected exactly 1", count);
		return 0;
	}
	return found;
}

// --- D: advertised slots (session creation copies SessionMaxPlayerCount) ---

static void ApplySessionMaxPlayers()
{
	auto* hooks = g_self ? g_self->hooks : nullptr;
	if (!s_slots.On() || !s_more.On() || !hooks || !hooks->ObjectWalker || !hooks->ObjectWalker->IsReady || !hooks->ObjectWalker->IsReady())
		return;
	const int want = MorePlayerConfig::MaxPlayers();
	PluginObjectInfo objects[16];
	const int n = hooks->ObjectWalker->FindObjectsByClassNameInto("CrExperienceDefinition", PluginObjectLookup_Both, objects, 16);
	int changed = 0;
	for (int i = 0; i < n && i < 16; ++i)
	{
		int32_t* slots = g_sessionMax.In(objects[i].object);
		if (slots && *slots != want)
		{
			LOG_INFO("%s: SessionMaxPlayerCount %d -> %d", objects[i].objectName, *slots, want);
			*slots = want;
			++changed;
		}
	}
	LOG_INFO("CrExperienceDefinition: %d found, %d changed (want %d)", n, changed, want);
}

// Grows GameState.PlayerProfessionStates to 4 + 4 * (MaxPlayers - 4) entries (idempotent), 12 bytes each:
// { uint8 type; int32 playerId @4; bool possessed @8 }. The first 4 stay as the game made them.
static void EnsureProfessionSlots()
{
	if (!s_prof.On() || !s_more.On()) return;
	auto* mem = g_self->hooks->Memory;
	if (!mem->IsAllocatorAvailable || !mem->IsAllocatorAvailable()) return;
	SDK::UWorld* world = PluginSdkRuntime::GetWorld();
	if (!world) return;
	SDK::AGameStateBase** gsp = g_worldState.In(world);
	RawArray* arr = (gsp && *gsp) ? g_states.In(*gsp) : nullptr;
	if (!arr) return;
	const int want = 4 + 4 * (MorePlayerConfig::MaxPlayers() - 4);
	__try
	{
		if (arr->num >= want) return;
		// Only the real thing: 4 entries, types 0..3 in order, data present.
		if (arr->num != 4 || !arr->data) return;
		for (int i = 0; i < 4; ++i) if (arr->data[i * 12] != i) return;
		uint8_t* buf = static_cast<uint8_t*>(mem->Alloc(static_cast<size_t>(want) * 12, 16));
		if (!buf) return;
		memcpy(buf, arr->data, 4 * 12);
		for (int i = 4; i < want; ++i)
		{
			uint8_t* e = buf + i * 12;
			memset(e, 0, 12);
			e[0] = static_cast<uint8_t>(i % 4);
			*reinterpret_cast<int32_t*>(e + 4) = -1;
		}
		uint8_t* old = arr->data;
		arr->data = buf;
		arr->num = want;
		arr->max = want;
		mem->Free(old);
		LOG_INFO("PlayerProfessionStates: 4 -> %d slots", want);
	}
	__except (EXCEPTION_EXECUTE_HANDLER)
	{
		LOG_ERROR("PlayerProfessionStates: read failed, extra profession slots not added");
	}
}

static void OnAnyWorldBeginPlay(SDK::UWorld*, const char*) { ApplySessionMaxPlayers(); EnsureProfessionSlots(); }
static void OnExperienceLoadComplete() { ApplySessionMaxPlayers(); EnsureProfessionSlots(); }
static void OnTick(float dt)
{
	static float acc = 0; static std::string last;
	acc += dt; if (acc < 3.f) return; acc = 0;
	auto* w = g_self->hooks->ObjectWalker;
	if (!s_diag.On() || !w || !w->IsReady || !w->IsReady()) return;
	PluginObjectInfo o[32];
	const int n = w->FindObjectsByClassNameInto("BP_PlayerCharacter_C", PluginObjectLookup_Both, o, 32);
	std::string sig; char b[160];
	for (int i = 0; i < n && i < 32; ++i)
	{
		if (o[i].objectFlags & 0x10) continue; // skip class default objects
		void** ow = g_owner.In(o[i].object); void** co = g_controller.In(o[i].object); uint8_t* pr = g_pawnProf.In(o[i].object);
		snprintf(b, sizeof(b), "\n  %s prof=%d owner=%p controller=%p", o[i].objectName, pr ? *pr : -1, ow ? *ow : nullptr, co ? *co : nullptr);
		sig += b;
	}
	if (sig != last) { last = sig; LOG_INFO("Pawns:%s", sig.c_str()); }
}

static void OnPlayerJoined(void*) { EnsureProfessionSlots(); }


// --- F: two game checks that stop a duplicate profession (found by byte pattern, refused if not exactly one match) ---
// SetProfession refuses a profession another pawn already has: the 5th pawn would keep no skin.
// CanBePossessed refuses a pawn whose profession is already selected: the 5th player could not move.

struct Pat { uint8_t b[64]; bool w[64]; int n = 0; };
static Pat ParsePat(const char* s)
{
	Pat p;
	while (*s && p.n < 64)
	{
		while (*s == ' ') ++s;
		if (!*s) break;
		if (s[0] == '?') { p.w[p.n] = true; p.b[p.n++] = 0; s += 2; }
		else { p.w[p.n] = false; p.b[p.n++] = static_cast<uint8_t>(strtoul(std::string(s, 2).c_str(), nullptr, 16)); s += 2; }
	}
	return p;
}

// All matches of p in [base, base+size); stops after 4.
static int ScanFor(const Pat& p, const uint8_t* base, size_t size, uintptr_t* out)
{
	int found = 0;
	__try
	{
		for (size_t i = 0; i + p.n <= size && found < 4; ++i)
		{
			int k = 0;
			while (k < p.n && (p.w[k] || base[i + k] == p.b[k])) ++k;
			if (k == p.n) out[found++] = reinterpret_cast<uintptr_t>(base + i);
		}
	}
	__except (EXCEPTION_EXECUTE_HANDLER) { return -1; }
	return found;
}

struct CodePatch { uintptr_t addr = 0; uint8_t orig[6] = {}; size_t len = 0; };
static CodePatch g_setProfessionPatch, g_canPossessPatch, g_noOwnerPatch;

static bool TextRange(const uint8_t*& base, size_t& size)
{
	auto* mz = reinterpret_cast<const uint8_t*>(GetModuleHandleW(nullptr));
	auto* nt = reinterpret_cast<const IMAGE_NT_HEADERS*>(mz + reinterpret_cast<const IMAGE_DOS_HEADER*>(mz)->e_lfanew);
	auto* sec = IMAGE_FIRST_SECTION(nt);
	for (int i = 0; i < nt->FileHeader.NumberOfSections; ++i)
		if (memcmp(sec[i].Name, ".text", 5) == 0) { base = mz + sec[i].VirtualAddress; size = sec[i].Misc.VirtualSize; return true; }
	return false;
}

static bool ApplyNops(CodePatch& cp, uintptr_t addr, size_t len, uint8_t expect0, const char* what)
{
	auto* mem = g_self->hooks->Memory;
	uint8_t nops[6] = { 0x90, 0x90, 0x90, 0x90, 0x90, 0x90 };
	if (!mem->Read(addr, cp.orig, len) || cp.orig[0] != expect0 || !mem->Patch(addr, nops, len))
	{
		LOG_ERROR("%s: not patched (unexpected code)", what);
		return false;
	}
	cp.addr = addr; cp.len = len;
	LOG_INFO("%s: check removed at %p", what, reinterpret_cast<void*>(addr));
	return true;
}

static void PatchDuplicateProfessionChecks()
{
	const uint8_t* base; size_t size;
	if (!TextRange(base, size)) { LOG_ERROR("No .text section: duplicate profession checks stay on"); return; }
	uintptr_t hit[4];

	// SetProfession: push rbx/rbp/r15; sub rsp,50; lea rbx,[rcx+X]; movzx r15d,dl; mov rbp,rcx; cmp dl,[rbx]; jne
	Pat sp = ParsePat("53 55 41 57 48 83 EC 50 48 8D 99 ?? ?? 00 00 44 0F B6 FA 48 8B E9 3A 13 75 ??");
	if (ScanFor(sp, base, size, hit) == 1)
	{
		const uint8_t* fn = reinterpret_cast<const uint8_t*>(hit[0]);
		// then: cmp [rbx+X], r15b ; je <return false>
		Pat ref = ParsePat("44 38 BB ?? ?? 00 00 0F 84");
		ref.b[3] = fn[11]; ref.w[3] = false; ref.b[4] = fn[12]; ref.w[4] = false;
		uintptr_t r[4];
		if (ScanFor(ref, fn, 0x300, r) == 1) ApplyNops(g_setProfessionPatch, r[0] + 7, 6, 0x0F, "SetProfession");
		else LOG_ERROR("SetProfession: refusal not found, not patched");
	}
	else LOG_ERROR("SetProfession: function not found, not patched");

	// CanBePossessed: ... IsProfessionSelected(); cmp [rbx-3C8],0; jne; cmp [rbx+X],0; jne; test al,al; jne ; mov al,1
	Pat cp = ParsePat("0F B6 93 ?? ?? 00 00 48 8B CF E8 ?? ?? ?? ?? 48 83 BB ?? ?? ?? ?? 00 75 ?? 48 83 BB ?? ?? 00 00 00 75 ?? 84 C0 75 ?? B0 01");
	if (ScanFor(cp, base, size, hit) == 1) ApplyNops(g_canPossessPatch, hit[0] + cp.n - 4, 2, 0x75, "CanBePossessed");
	else LOG_ERROR("CanBePossessed: not found, not patched");

	// SetPlayerSelectedProfession: "mov [rdx+4],ebp" stores the PlayerId in the free slot. Skipping it keeps every slot
	// free, so the replicated array never shows a profession as taken and vanilla clients can pick any profession.
	Pat np = ParsePat("89 6A 04 48 63 86 ?? ?? 00 00 48 8B 96 ?? ?? 00 00");
	if (ScanFor(np, base, size, hit) == 1) ApplyNops(g_noOwnerPatch, hit[0], 3, 0x89, "SetPlayerSelectedProfession(owner store)");
	else LOG_ERROR("SetPlayerSelectedProfession: owner store not found, not patched");
}

static void RestoreCodePatch(CodePatch& cp)
{
	if (cp.addr) g_self->hooks->Memory->Patch(cp.addr, cp.orig, cp.len);
	cp = CodePatch{};
}

static void LogLine(PluginConsoleLineKind, const char* text, void*) { LOG_INFO("console: %s", text); }
static void IgnoreDone(void*) {}

extern "C" {

__declspec(dllexport) void OnPluginLoadHooks(IPluginSelf* self, IPluginHookScanner* scan)
{
	PluginMap::DeclareFeatures(scan, self, s_more, s_slots, s_prof, s_diag);
	PluginMap::ResolveFields(scan, self, g_sessionMax, g_states, g_stateSize, g_worldState, g_owner, g_controller, g_pawnProf);
	g_preLogin = PluginMap::Function(scan, self, "ACrGameModeBase::PreLogin", nullptr);
	g_profession = PluginMap::Function(scan, self, "ACrGameModeBase::GetProfessionForNewPlayer", nullptr);
}

__declspec(dllexport) PluginInfo* GetPluginInfo() { return &s_pluginInfo; }

__declspec(dllexport) bool PluginInit(IPluginSelf* self)
{
	PluginSdkRuntime::Init(self->hooks);
	g_self = self;
	MorePlayerConfig::Initialize(self);
	if (!MorePlayerConfig::IsEnabled())
	{
		LOG_WARN("MorePlayer is disabled in config");
		return true;
	}
	if (!s_more.On())
	{
		LOG_ERROR("The mod loader does not know PreLogin / GetProfessionForNewPlayer on this server build: MorePlayer is off");
		return true;
	}

	const int max = MorePlayerConfig::MaxPlayers();
	IPluginHooks* hooks = self->hooks;

	// B first: without it the 5th player crashes the server, so A is not applied if B fails.
	g_professionHook = hooks->Hooks->Install(g_profession, reinterpret_cast<void*>(&Hook_GetProfessionForNewPlayer),
		reinterpret_cast<void**>(&g_origProfession));
	if (!g_professionHook)
	{
		LOG_ERROR("Could not hook GetProfessionForNewPlayer: the player limit stays at 4");
		return true;
	}

	g_limitByte = FindLimitByte(g_preLogin);
	uint8_t was = 0;
	const uint8_t value = static_cast<uint8_t>(max);
	if (g_limitByte && hooks->Memory->Read(g_limitByte, &was, 1) && was == 4 && hooks->Memory->Patch(g_limitByte, &value, 1))
		LOG_INFO("PreLogin player limit 4 -> %d", max);
	else
	{
		g_limitByte = 0;
		LOG_ERROR("PreLogin limit not patched: the player limit stays at 4");
		return true;
	}

	// C: the engine's own capacity check (AGameSession::AtCapacity).
	char line[64];
	snprintf(line, sizeof(line), "net.MaxPlayersOverride %d", max);
	hooks->Console->ExecuteWithEngine(self, line, LogLine, IgnoreDone, nullptr);

	PatchDuplicateProfessionChecks();

	// D: now if the objects are loaded, and again on each world / experience load.
	hooks->World->RegisterOnAnyWorldBeginPlay(OnAnyWorldBeginPlay);
	hooks->World->RegisterOnExperienceLoadComplete(OnExperienceLoadComplete);
	hooks->Players->RegisterOnPlayerJoined(OnPlayerJoined);
	hooks->Engine->RegisterOnTick(OnTick);
	ApplySessionMaxPlayers();
	EnsureProfessionSlots();

	LOG_INFO("MorePlayer active, MaxPlayers=%d", max);
	return true;
}

__declspec(dllexport) void PluginShutdown()
{
	if (g_self && g_self->hooks)
	{
		IPluginHooks* hooks = g_self->hooks;
		hooks->Engine->UnregisterOnTick(OnTick);
		hooks->World->UnregisterOnAnyWorldBeginPlay(OnAnyWorldBeginPlay);
		hooks->World->UnregisterOnExperienceLoadComplete(OnExperienceLoadComplete);
		if (g_limitByte)
		{
			const uint8_t four = 4;
			hooks->Memory->Patch(g_limitByte, &four, 1);
		}
		RestoreCodePatch(g_setProfessionPatch); RestoreCodePatch(g_canPossessPatch); RestoreCodePatch(g_noOwnerPatch);
		if (g_professionHook) hooks->Hooks->Remove(g_professionHook);
	}
	g_limitByte = 0;
	g_professionHook = nullptr;
	g_self = nullptr;
}

}
