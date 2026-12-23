// Procedural Armor Destruction - the people around react to the state of the player's armour (0.30.0)
// made on request, and
// made on request. No plugin file: the lines are texts (translatable, React_...
// in the language file), the voices loose files of an optional pack, the blacksmith's offer a key (shown by SkyPrompt).
// SPDX-License-Identifier: GPL-3.0-or-later
#include "React.h"

#include "Element.h"
#include "ReactCore.h"
#include "Settings.h"
#include "Text.h"
#include "TextFile.h"
#include "Wear.h"

#include <chrono>
#include <random>

// its header calls GetModuleHandle with a wide name; this project builds the narrow way: the wide one for it only
#pragma push_macro("GetModuleHandle")
#undef GetModuleHandle
#define GetModuleHandle GetModuleHandleW
#include "SkyPromptAPI/SkyPrompt/API.hpp"
#pragma pop_macro("GetModuleHandle")

namespace PAD::React
{
	namespace
	{
		using Clock = std::chrono::steady_clock;
		using namespace ReactCore;

		std::vector<Line>               g_lines;
		std::unordered_set<std::string> g_said;  // the lines said already (they come back once all were)
		std::mt19937                    g_rng{ std::random_device{}() };
		Clock::time_point               g_lastLook{}, g_lastLine{};

		// what someone saw the last time they spoke of it
		struct Met
		{
			Clock::time_point when{};
			int               look = 0;
		};
		std::unordered_map<RE::FormID, Met> g_met;

		// what happened lately (OnBroke and the others). A default time: never
		struct Lately
		{
			Clock::time_point helmet{}, shield{}, blade{}, element{}, shift{}, dragon{}, mended{}, powder{};
			std::uint32_t     weapon = 0;  // kNeedSword or kNeedAxe
			bool              horns = false;
			int               kind = -1;   // kFire... kMagic
			int               ruined = 0;  // pieces of the player's ruined or destroyed this session
			int               clean = 0;   // fights in a row without a mark
			bool              fighting = false;
		};
		Lately g_lately;

		struct Event
		{
			RE::ActorHandle victim;
			bool            whole = false;  // in ruins or destroyed, not a part only
			int             self = kSelfBreak;  // 0.34.0: what the victim speaks of (SelfSituation)
			std::uint32_t   has = 0;            // ... kNeedSword or kNeedAxe
		};
		std::vector<Event> g_events;

		bool Within(Clock::time_point a_when, float a_seconds) { return a_when != Clock::time_point{} && Clock::now() - a_when < std::chrono::duration<float>(a_seconds); }

		void LoadLines()
		{
			int        bad = 0;
			const auto text = TextFile::ReadUtf8("Data\\SKSE\\Plugins\\ProceduralArmorDestructionENB_Lines.tsv");
			g_lines = Parse(text, &bad);
			logger::info("react: {} line(s) read{}", g_lines.size(), bad ? std::format(", {} left out (not readable, or an id twice)", bad) : std::string());
		}

		bool IsIn(RE::Actor* a_actor, std::initializer_list<RE::FormID> a_factions)  // of Skyrim.esm
		{
			return std::ranges::any_of(a_factions, [&](RE::FormID f) {
				auto* faction = RE::TESForm::LookupByID<RE::TESFaction>(f);
				return faction && a_actor->IsInFaction(faction);
			});
		}

		bool IsPerson(RE::Actor* a_actor)
		{
			static auto npcKeyword = RE::TESForm::LookupByID<RE::BGSKeyword>(0x13794);  // ActorTypeNPC
			return a_actor && !a_actor->IsDead() && a_actor->Is3DLoaded() && !a_actor->IsPlayerRef() && !a_actor->IsChild() &&
			       (!npcKeyword || !a_actor->GetRace() || a_actor->GetRace()->HasKeyword(npcKeyword));
		}

		int RoleOf(RE::Actor* a_actor)
		{
			if (a_actor->IsPlayerTeammate())
				return kRoleFollower;
			if (Wear::IsSmith(a_actor))
				return kRoleSmith;
			// 0.30.3: the game's flag is not set on every guard: their factions too (IsGuardFaction, GuardDialogueFaction)
			if (a_actor->IsGuard() || IsIn(a_actor, { 0x86EEE, 0x2BE3B }))
				return kRoleGuard;
			if (IsIn(a_actor, { 0x50920, 0x50922 }))  // jarls, stewards
				return kRoleNoble;
			if (IsIn(a_actor, { 0x1F259, 0x5091E, 0x50921 }))  // the College, court wizards, spell sellers
				return kRoleMage;
			if (IsIn(a_actor, { 0x53514, 0xCF8F9 }))
				return kRoleBard;
			if (IsIn(a_actor, { 0x51596 }))  // JobMerchantFaction
				return kRoleMerchant;
			if (IsIn(a_actor, { 0x60028 }))
				return kRoleBeggar;
			if (IsIn(a_actor, { 0x6B18C, 0x73EE0, 0x73EE1, 0x73EE2, 0x73EE3 }))  // the soldiers of the civil war
				return kRoleSoldier;
			if (IsIn(a_actor, { 0x51591, 0x51597, 0x51595, 0x4E509 }))  // farmers, miners, lumberjacks, hunters
				return kRoleWorker;
			if (auto* body = a_actor->GetWornArmor(RE::BGSBipedObjectForm::BipedObjectSlot::kBody); body && body->HasKeywordString("ClothingRich"))
				return kRoleNoble;
			return kRoleFolk;
		}

		// the line in the player's language: the language file's (key React_<id>), else the list's French, else its English
		std::string LineText(const Line& a_line)
		{
			const std::string key = std::format("React_{}", a_line.id);
			return Text::GetOr(key, Text::Language() == "FRENCH" && !a_line.french.empty() ? a_line.french.c_str() : a_line.english.c_str());
		}

		// ---------------------------------------------------------------- 0.30.1: the game's own dialogue (tools\make_powder_esp.py)
		constexpr const char* kPlugin = "ProceduralArmorDestruction.esp";
		RE::TESGlobal*                  g_priceOf = nullptr;
		RE::TESGlobal*                  g_enough = nullptr;
		RE::TESTopic*                   g_ask = nullptr;          // "Can you mend my armour?"
		std::array<RE::TESTopicInfo*, 2> g_yes{};                  // the blacksmith's answers that mend
		RE::TESGlobal*                  g_line = nullptr;         // 0.31.0: the number of the line to say: the condition of each answer reads it
		std::array<RE::TESTopic*, kSituations> g_topics{};         // one for each situation
		constexpr RE::FormID            kTopics = 0x810, kInfos = 0x8B0;  // as tools\make_powder_esp.py numbers them
		bool                            g_mended = false;         // in this conversation already

		void FindDialogue()
		{
			auto dh = RE::TESDataHandler::GetSingleton();
			if (!dh || !dh->LookupModByName(kPlugin)) {
				logger::info("react: {} not there - no line at blacksmiths, reactions without lips", kPlugin);
				return;
			}
			g_priceOf = dh->LookupForm<RE::TESGlobal>(0x803, kPlugin);
			g_enough = dh->LookupForm<RE::TESGlobal>(0x804, kPlugin);
			g_ask = dh->LookupForm<RE::TESTopic>(0x806, kPlugin);
			for (RE::FormID i = 0; i < g_yes.size(); ++i)
				g_yes[i] = dh->LookupForm<RE::TESTopicInfo>(0x807 + i, kPlugin);
			g_line = dh->LookupForm<RE::TESGlobal>(0x80A, kPlugin);
			int found = 0;
			for (int i = 0; i < kSituations; ++i)
				found += (g_topics[i] = dh->LookupForm<RE::TESTopic>(kTopics + static_cast<RE::FormID>(i), kPlugin)) != nullptr;
			logger::info("react: {}: the line at blacksmiths {}, {} situation(s) of {}{}", kPlugin, g_priceOf && g_enough && g_ask && g_yes[0] ? "found" : "MISSING", found, static_cast<int>(kSituations),
				g_line ? "" : ", NO PAD_Line (an older plugin file?): subtitles only");
		}

		// before the player speaks to a blacksmith: the price, whether they can pay, and the words of the line
		void PriceDialogue(RE::PlayerCharacter* a_player)
		{
			if (!g_priceOf || !g_enough || !g_ask)
				return;
			const int price = Settings::Get().smithRepair ? Wear::SmithQuote() : 0;
			g_priceOf->value = static_cast<float>(price);
			g_enough->value = a_player->GetGoldAmount() >= price ? 1.0f : 0.0f;
			static int told = -1;
			if (price > 0 && price != told) {
				told = price;
				g_ask->fullName = Text::F("SmithAsk", price).c_str();
			}
		}

		void Mend()
		{
			if (g_mended || !g_priceOf || g_priceOf->value <= 0.0f)
				return;
			g_mended = true;
			g_priceOf->value = 0.0f;
			auto topics = RE::MenuTopicManager::GetSingleton();
			auto ref = topics ? topics->speaker.get() : nullptr;
			auto smith = ref ? ref->As<RE::Actor>() : nullptr;
			logger::info("react: {} was asked to mend by dialogue", smith ? smith->GetDisplayFullName() : "a blacksmith");
			Wear::SmithRepair(smith);
		}

		// the answer is being said (seen here each frame; the game's event says it too: whichever comes first)
		void WatchAnswer()
		{
			auto topics = RE::MenuTopicManager::GetSingleton();
			if (auto now = topics ? topics->currentTopicInfo : nullptr; now && std::ranges::find(g_yes, now) != g_yes.end())
				Mend();
		}

		// 0.30.11: a file of the game's Data, loose or in an archive (the voice pack is one: ProceduralArmorDestruction.bsa)
		bool InData(const std::string& a_path)
		{
			RE::BSResourceNiBinaryStream in(a_path.c_str());
			return in.good();
		}

		// true: the game says it itself (subtitle, lips); only where the voice pack has that person's voice
		bool SayIt(RE::Actor* a_actor, const Line& a_line)
		{
			auto          base = a_actor->GetActorBase();
			RE::TESTopic* topic = g_topics[a_line.situation];
			if (!topic || !g_line || a_line.number < 0 || !Settings::Get().reactVoice || !base || !base->voiceType || !base->voiceType->GetFormEditorID())
				return false;
			if (!InData(std::format("Sound\\Voice\\{}\\{}\\pad_talk_pad_s{:02}_{:08x}_1.fuz", kPlugin, base->voiceType->GetFormEditorID(), a_line.situation, kInfos + static_cast<RE::FormID>(a_line.number)))) {
				if (Settings::Get().debugLog)
					logger::info("react: no voice of the pack for {} ({}), line {}", a_actor->GetDisplayFullName(), base->voiceType->GetFormEditorID(), a_line.id);
				return false;
			}
			auto vm = RE::BSScript::Internal::VirtualMachine::GetSingleton();
			auto policy = vm ? vm->GetObjectHandlePolicy() : nullptr;
			if (!policy)
				return false;
			const auto handle = policy->GetHandleForObject(static_cast<RE::VMTypeID>(RE::FormType::ActorCharacter), a_actor);
			RE::BSTSmartPointer<RE::BSScript::Object> object;
			if (handle == policy->EmptyHandle())
				return false;
			if (!vm->FindBoundObject(handle, "Actor", object) || !object) {
				if (!vm->CreateObject("Actor", object) || !object || !vm->GetObjectBindPolicy())
					return false;
				vm->GetObjectBindPolicy()->BindObject(object, handle);
			}
			RE::BSTSmartPointer<RE::BSScript::IStackCallbackFunctor> none;
			g_line->value = static_cast<float>(a_line.number);  // the answer whose condition is this number is the one said
			RE::Actor*    as = nullptr;
			bool          inHead = false;
			const bool    sent = vm->DispatchMethodCall(object, "Say", RE::MakeFunctionArguments(std::move(topic), std::move(as), std::move(inHead)), none);
			if (Settings::Get().debugLog || !sent)
				logger::info("react: {} {} by the game's dialogue", a_line.id, sent ? "said" : "could not be said");
			return sent;
		}

		// the voice types the pack has no folder for (followers of mods): Sound\PAD\Voice\Default\Male (or Female)\<id>.xwm, no lips
		void Speak(RE::Actor* a_actor, const Line& a_line)
		{
			const auto& s = Settings::Get();
			auto        base = a_actor->GetActorBase();
			auto        audio = RE::BSAudioManager::GetSingleton();
			if (!s.reactVoice || !base || !audio)
				return;
			const std::string rel = std::format("Sound\\PAD\\Voice\\Default\\{}\\{}.xwm", base->GetSex() == RE::SEX::kFemale ? "Female" : "Male", a_line.id);
			if (!InData(rel))
				return;
			RE::BSResource::ID id;
			id.GenerateFromPath(rel.c_str());
			RE::BSSoundHandle h;
			audio->GetSoundHandleByFile(h, id, 0x1A, 0);
			if (!h.IsValid()) {
				logger::info("react: {} found but the game would not play it", rel);
				return;
			}
			if (auto node = a_actor->Get3D(false))
				h.SetObjectToFollow(node);
			h.SetVolume(s.reactVolume);
			h.Play();
			if (s.debugLog)
				logger::info("react: voice {}", rel);
		}

		// a_who says a_line: by the game's dialogue (lips, subtitle), else a message, and the sound alone when there is one
		bool Tell(RE::Actor* a_who, const Line& a_line, int a_role)  // 0.32.0: true if the game's dialogue said it
		{
			const bool said = SayIt(a_who, a_line);
			// the game's subtitle shows the English line: the message too only when subtitles are off, or for another language
			const auto subtitles = RE::GetINISetting("bGeneralSubtitles:Interface");
			if (const auto text = LineText(a_line); !said || !subtitles || !subtitles->GetBool() || text != a_line.english)
				RE::SendHUDMessage::ShowHUDMessage(Text::F("ReactSay", std::string(a_who->GetDisplayFullName()), text).c_str());
			if (!said)
				Speak(a_who, a_line);
			g_lastLine = Clock::now();
			if (Settings::Get().debugLog)
				logger::info("react: {} ({}) - {} [{}]", a_who->GetDisplayFullName(), kRoleNames[a_role], a_line.id, kNames[a_line.situation]);
			return said;
		}

		bool Unkind(RE::Actor* a_who)  // a friend is never unkind; nobody is when it is turned off
		{
			if (!Settings::Get().reactUnkind)
				return false;
			if (a_who->IsPlayerTeammate())
				return true;  // their teasing
			auto* me = RE::PlayerCharacter::GetSingleton()->GetActorBase();
			auto* them = a_who->GetActorBase();
			auto* tie = me && them ? RE::BGSRelationship::GetRelationship(me, them) : nullptr;
			return !tie || tie->level.underlying() > static_cast<std::uint8_t>(RE::BGSRelationship::RELATIONSHIP_LEVEL::kFriend);
		}

		// what a_who sees of the player, and where they are
		Scene SceneFor(RE::PlayerCharacter* a_player, RE::Actor* a_who, const Scene& a_worn)
		{
			Scene s = a_worn;
			s.role = RoleOf(a_who);
			s.unkind = Unkind(a_who);
			using S = RE::BGSBipedObjectForm::BipedObjectSlot;
			s.helmetLost = Within(g_lately.helmet, 1200.0f) && !a_player->GetWornArmor(S::kHair) && !a_player->GetWornArmor(S::kHead);
			s.shield = Within(g_lately.shield, 900.0f) && !a_player->GetWornArmor(S::kShield);
			s.blade = Within(g_lately.blade, 900.0f);
			const auto need = [&](bool a_if, std::uint32_t a_bit) { s.has |= a_if ? a_bit : 0u; };
			need(s.blade, g_lately.weapon);
			need(s.helmetLost && g_lately.horns, kNeedHorns);
			need(s.shield, kNeedShield);
			need(a_player->GetWornArmor(S::kRing) != nullptr, kNeedRing);
			need(a_player->GetWornArmor(static_cast<S>(1u << 16)) != nullptr || a_player->GetWornArmor(static_cast<S>(1u << 17)) != nullptr, kNeedCloak);  // slots 46 and 47: where cloak mods put them
			need(IsIn(a_who, { 0x5091B, 0xDEE93, 0x9CC97 }), kNeedHost);
			if (Within(g_lately.element, 900.0f))
				s.element = g_lately.kind;
			if (auto it = g_met.find(a_who->GetFormID()); it != g_met.end()) {
				s.again = s.look > 0 && it->second.look > 0 && s.look >= it->second.look && g_lately.mended < it->second.when;
				s.fixed = s.look == 0 && it->second.look >= 2 && g_lately.mended > it->second.when;
			}
			s.powder = Within(g_lately.powder, 90.0f);
			s.often = g_lately.ruined >= 4;
			s.intact = s.intact && g_lately.clean >= 3;
			s.shift = Within(g_lately.shift, 1200.0f);
			s.dragon = Within(g_lately.dragon, 900.0f);
			if (s.role == kRoleFollower)
				s.ownTorn = Wear::LookOfActor(a_who) > 0;
			if (auto* v = a_player->AsActorValueOwner())
				s.lowHealth = v->GetActorValue(RE::ActorValue::kHealth) < v->GetPermanentActorValue(RE::ActorValue::kHealth) * 0.25f;
			auto* cell = a_player->GetParentCell();
			if (cell && cell->IsInteriorCell()) {
				if (auto* at = a_player->GetCurrentLocation()) {
					s.inn = at->HasKeywordID(0x1CB87);
					s.court = at->HasKeywordID(0x1CD57);
					s.temple = at->HasKeywordID(0x1CD56) && IsIn(a_who, { 0x5159A, 0xA2526, 0x656EA, 0xECC44, 0xC13FD, 0x103961 });
				}
			} else if (cell) {
				if (auto* sky = RE::Sky::GetSingleton(); sky && sky->currentWeather)
					s.cold = sky->currentWeather->data.flags.any(RE::TESWeather::WeatherDataFlag::kSnow);
				if (auto* calendar = RE::Calendar::GetSingleton())
					s.night = calendar->GetHour() >= 22.0f || calendar->GetHour() < 5.0f;
			}
			return s;
		}

		// 0.31.0: a piece broke in a fight: the enemy who sees it, the follower near, or the one whose armour it is
		void Combat(RE::PlayerCharacter* a_player)
		{
			const auto  events = std::exchange(g_events, {});
			const auto& s = Settings::Get();
			if (events.empty() || !s.reactCombat || Within(g_lastLine, (std::max)(3.0f, s.reactCombatEvery)))
				return;
			// the player's own breaks first, the whole ones before the parts
			const auto rank = [](const Event& e) {
				const auto a = e.victim.get();
				return (a && a->IsPlayerRef() ? 2 : 0) + (e.whole ? 1 : 0);
			};
			const auto e = *std::ranges::max_element(events, {}, rank);
			const auto victim = e.victim.get();
			if (!victim || (victim->IsPlayerRef() && !a_player->IsInCombat()))
				return;  // the test key out of a fight: the people around speak of it in their own time
			const float               reach = s.reactRange * 3.0f;
			const auto                away = [&](const RE::NiPointer<RE::Actor>& a) { return a->GetPosition().GetDistance(a_player->GetPosition()); };
			RE::NiPointer<RE::Actor> who;
			int                       situation = kSelfBreak;
			Scene                    scene;
			if (victim->IsPlayerRef()) {
				std::vector<RE::NiPointer<RE::Actor>> foes, friends;
				if (auto pl = RE::ProcessLists::GetSingleton())
					for (auto& h : pl->highActorHandles)
						if (auto a = h.get(); IsPerson(a.get()) && away(a) <= reach) {
							if (a->IsPlayerTeammate())
								friends.push_back(a);
							else if (a->IsInCombat() && a->IsHostileToActor(a_player))
								foes.push_back(a);
						}
				const bool  ally = !friends.empty() && (foes.empty() || std::bernoulli_distribution(0.5)(g_rng));
				const auto& from = ally ? friends : foes;
				if (from.empty())
					return;
				who = *std::ranges::min_element(from, {}, away);
				situation = ally ? (e.whole ? kAllyRuin : kAllyBreak) : (e.whole ? kEnemyRuin : kEnemyBreak);
			} else if (IsPerson(victim.get()) && victim->IsInCombat() && away(victim) <= reach) {
				who = victim;
				// 0.34.0: by part; the brigands' lines for bandits only
				situation = e.self;
				scene.has = e.has;
				if (victim->IsHostileToActor(a_player) && !victim->IsPlayerTeammate())
					scene.has |= kNeedFoe | (IsIn(victim.get(), { 0x1BCC0 }) ? kNeedBandit : 0u);  // BanditFaction
				else
					scene.has |= kNeedFriend;
			}
			if (!who)
				return;
			scene.look = 3;
			scene.unkind = s.reactUnkind;
			if (auto* line = Pick(g_lines, scene, g_said, g_rng, situation))
				Tell(who.get(), *line, who->IsPlayerTeammate() ? kRoleFollower : kRoleFolk);
		}

		// ---------------------------------------------------------------- the blacksmith's offer
		std::uint16_t g_client = 0;  // SkyPrompt's number for us (0: not installed)
		RE::FormID    g_smith = 0;   // the blacksmith looked at, who could mend something
		int           g_price = 0;

		class SmithPrompt : public SkyPromptAPI::PromptSink
		{
		public:
			static SmithPrompt* Get()
			{
				static SmithPrompt s;
				return &s;
			}
			void Set(const std::string& a_text, RE::FormID a_ref)
			{
				text = a_text;
				keys[0] = { RE::INPUT_DEVICE::kKeyboard, static_cast<SkyPromptAPI::ButtonID>(Settings::Get().smithKey) };
				prompt[0] = SkyPromptAPI::Prompt(text, 1, 1, SkyPromptAPI::kSinglePress, a_ref, std::span(keys));
			}
			void ProcessEvent(SkyPromptAPI::PromptEvent a_event) const override
			{
				if (a_event.type == SkyPromptAPI::kAccepted)
					SKSE::GetTaskInterface()->AddTask([]() { Wear::SmithRepair(); });
			}
			std::span<const SkyPromptAPI::Prompt> GetPrompts() const override { return std::span(prompt); }

			bool shown = false;

		private:
			std::string                                                         text;
			std::array<std::pair<RE::INPUT_DEVICE, SkyPromptAPI::ButtonID>, 1> keys{};
			std::array<SkyPromptAPI::Prompt, 1>                                 prompt{ SkyPromptAPI::Prompt() };
		};

		void SmithOffer(RE::Actor* a_smith, int a_price)
		{
			auto  sink = SmithPrompt::Get();
			const RE::FormID id = a_smith ? a_smith->GetFormID() : 0;
			if (id == g_smith && a_price == g_price)
				return;
			g_smith = id;
			g_price = a_price;
			if (g_client && sink->shown) {
				SkyPromptAPI::RemovePrompt(sink, g_client);
				sink->shown = false;
			}
			if (!a_smith)
				return;
			const std::string text = Text::F("SmithOffer", std::string(a_smith->GetDisplayFullName()), a_price);
			if (g_client) {
				sink->Set(text, id);
				sink->shown = SkyPromptAPI::SendPrompt(sink, g_client);
			} else {
				// without SkyPrompt: said once each time the player turns to a blacksmith
				RE::SendHUDMessage::ShowHUDMessage(Text::F("SmithOfferKey", text, Text::GetOr("SmithKeyName", "G")).c_str());
			}
		}

		void LookAtSmith(RE::PlayerCharacter* a_player)
		{
			const auto& s = Settings::Get();
			RE::Actor*  smith = nullptr;
			int         price = 0;
			if (s.smithRepair && s.smithKey > 0 && !a_player->IsInCombat())
				if (auto pick = RE::CrosshairPickData::GetSingleton())
					if (auto ref = pick->GetActiveTarget().get())
						if (auto a = ref->As<RE::Actor>(); a && !a->IsDead() && !a->IsHostileToActor(a_player) && Wear::IsSmith(a) &&
															 a->GetPosition().GetDistance(a_player->GetPosition()) <= s.smithRange)
							if ((price = Wear::SmithQuote()) > 0)
								smith = a;
			SmithOffer(smith, smith ? price : 0);
		}
	}

	RE::BSTEventSink<RE::TESTopicInfoEvent>* TopicSink()
	{
		struct Sink : RE::BSTEventSink<RE::TESTopicInfoEvent>
		{
			RE::BSEventNotifyControl ProcessEvent(const RE::TESTopicInfoEvent* a_event, RE::BSTEventSource<RE::TESTopicInfoEvent>*) override
			{
				if (a_event && a_event->type == RE::TESTopicInfoEvent::TopicInfoEventType::kTopicBegin)
					if (auto info = RE::TESForm::LookupByID<RE::TESTopicInfo>(a_event->topicInfoFormID); info && std::ranges::find(g_yes, info) != g_yes.end())
						SKSE::GetTaskInterface()->AddTask([]() { Mend(); });
				return RE::BSEventNotifyControl::kContinue;
			}
		};
		static Sink s;
		return &s;
	}

	void Init()
	{
		LoadLines();
		FindDialogue();
		g_client = SkyPromptAPI::RequestClientID();
		logger::info("react: {}", g_client ? std::format("SkyPrompt answered (client {}): the blacksmith's offer is shown by it", g_client) :
		                                     std::string("SkyPrompt not installed - the blacksmith's offer is a message and a key"));
	}

	bool OnKey(std::uint32_t a_key)
	{
		const auto& s = Settings::Get();
		if (g_client || !g_smith || s.smithKey <= 0 || a_key != static_cast<std::uint32_t>(s.smithKey))
			return false;
		SKSE::GetTaskInterface()->AddTask([]() { Wear::SmithRepair(); });
		g_smith = 0;
		g_price = 0;
		return true;
	}

	void OnBroke(RE::Actor* a_victim, RE::TESObjectARMO* a_armor, int a_kind, Broke a_how, int a_zone)
	{
		if (!a_victim || !a_armor || !Settings::Get().react)
			return;
		if (g_events.size() < 32)
			g_events.push_back({ a_victim->GetHandle(), a_kind == kKindBody && a_how != Broke::kPart,
				a_kind == kKindOther ? static_cast<int>(kSelfBreak) :
				                       SelfSituation(a_kind == kKindHead ? Part::kHead : a_kind == kKindHands ? Part::kHands : a_kind == kKindFeet ? Part::kFeet : a_kind == kKindShield ? Part::kShield : Part::kBody,
										   a_zone, a_how != Broke::kPart) });
		if (!a_victim->IsPlayerRef())
			return;
		g_lately.clean = 0;
		g_lately.ruined += a_how != Broke::kPart;
		if (a_how == Broke::kGone && a_kind == kKindHead) {
			g_lately.helmet = Clock::now();
			g_lately.horns = a_armor->HasKeywordString("ArmorMaterialIron");
		}
		if (a_how == Broke::kGone && a_kind == kKindShield)
			g_lately.shield = Clock::now();
	}

	void OnSnapped(RE::Actor* a_actor, RE::TESObjectWEAP* a_weapon)
	{
		if (!a_actor || !a_weapon)
			return;
		using T = RE::WEAPON_TYPE;
		const auto type = a_weapon->GetWeaponType();
		const bool sword = type == T::kOneHandSword || type == T::kOneHandDagger || type == T::kTwoHandSword;
		const bool axe = type == T::kOneHandAxe || (type == T::kTwoHandAxe && !a_weapon->HasKeywordString("WeapTypeWarhammer"));
		if (!a_actor->IsPlayerRef()) {  // 0.34.0: theirs
			if (Settings::Get().react && g_events.size() < 32)
				g_events.push_back({ a_actor->GetHandle(), false, kSelfWeapon, sword ? kNeedSword : axe ? kNeedAxe : 0u });
			return;
		}
		if (!sword && !axe)
			return;  // the lines speak of a blade
		g_lately.blade = Clock::now();
		g_lately.weapon = sword ? kNeedSword : kNeedAxe;
	}

	void OnElement(RE::Actor* a_victim, int a_element, bool a_dragon)
	{
		if (!a_victim || !a_victim->IsPlayerRef())
			return;
		g_lately.element = Clock::now();
		if (a_dragon)
			g_lately.dragon = g_lately.element;
		switch (a_element) {
		case Element::kFire:
		case Element::kSun:
			g_lately.kind = kFire;
			break;
		case Element::kFrost:
			g_lately.kind = kIce;
			break;
		case Element::kShock:
			g_lately.kind = kShock;
			break;
		case Element::kAcid:
		case Element::kPoison:
			g_lately.kind = kAcid;
			break;
		default:
			g_lately.kind = kMagic;
		}
	}

	void OnShifted() { g_lately.shift = Clock::now(); }

	void OnMended(bool a_powder)
	{
		g_lately.mended = Clock::now();
		if (a_powder)
			g_lately.powder = g_lately.mended;
		// what was lost or marked is whole again
		g_lately.helmet = g_lately.shield = g_lately.blade = g_lately.element = g_lately.shift = {};
	}

	void Clear()
	{
		g_met.clear();
		g_events.clear();
		g_lately = {};
	}

	namespace
	{
		// 0.32.0: the person the player starts talking to, once their greeting is over, may say a line about the armour, as when
		// the player passes by (the same choice, the same waits). One try per conversation. Not while a quest holds the talk (blocking branches)
		RE::FormID        g_greetFor = 0;
		Clock::time_point g_greetOpened{};
		bool              g_greetTried = false;

		void Greet(const Clock::time_point& a_now)
		{
			const auto& s = Settings::Get();
			auto*       topics = RE::MenuTopicManager::GetSingleton();
			auto*       player = RE::PlayerCharacter::GetSingleton();
			if (!s.react || !s.reactGreet || !topics || !player)
				return;
			auto        ref = topics->speaker.get();
			auto*       who = ref ? ref->As<RE::Actor>() : nullptr;
			const auto  id = who ? who->GetFormID() : RE::FormID{ 0 };
			if (id != g_greetFor)
				g_greetFor = id, g_greetOpened = a_now, g_greetTried = false;
			if (!who || g_greetTried || a_now - g_greetOpened < std::chrono::milliseconds(1200) || a_now - g_greetOpened > std::chrono::seconds(15))
				return;
			if (topics->isGreetingPlayer || topics->waitingToAdvance)
				return;  // their greeting goes on
			g_greetTried = true;
			if (!IsPerson(who) || !topics->blockingBranches.empty() || who->IsHostileToActor(player))
				return;
			if (auto it = g_met.find(id); it != g_met.end() && a_now - it->second.when < std::chrono::duration<float>(s.reactSame))
				return;
			const Scene worn = Wear::PlayerScene();
			const Scene scene = SceneFor(player, who, worn);
			if (Fitting(scene).empty())
				return;
			const auto* line = Pick(g_lines, scene, g_said, g_rng);
			if (!line)
				return;
			g_met[id] = { a_now, worn.look };
			const bool said = Tell(who, *line, scene.role);
			// the game may not let a line be said in the middle of a conversation (its condition, its subtitle): the words are shown anyway
			const auto subtitles = RE::GetINISetting("bGeneralSubtitles:Interface");
			if (const auto text = LineText(*line); said && subtitles && subtitles->GetBool() && text == line->english)
				RE::SendHUDMessage::ShowHUDMessage(Text::F("ReactSay", std::string(who->GetDisplayFullName()), text).c_str());
			logger::info("react: greeting - {} on opening the conversation ({})", who->GetDisplayFullName(), line->id);
		}
	}

	void Tick()
	{
		const auto now = Clock::now();
		if (auto menus = RE::UI::GetSingleton(); menus && menus->IsMenuOpen(RE::DialogueMenu::MENU_NAME))
			Greet(now);
		else
			g_greetFor = 0;
		if (auto menus = RE::UI::GetSingleton(); g_ask && menus) {
			if (menus->IsMenuOpen(RE::DialogueMenu::MENU_NAME))
				WatchAnswer();
			else
				g_mended = false;
		}
		if (now - g_lastLook < std::chrono::milliseconds(800))
			return;
		g_lastLook = now;
		auto player = RE::PlayerCharacter::GetSingleton();
		auto ui = RE::UI::GetSingleton();
		if (!player || !player->Is3DLoaded() || !ui || ui->GameIsPaused() || ui->IsMenuOpen(RE::DialogueMenu::MENU_NAME))
			return;
		PriceDialogue(player);
		LookAtSmith(player);
		const auto& s = Settings::Get();
		if (!s.react) {
			g_events.clear();
			return;
		}
		const Scene worn = Wear::PlayerScene();
		// the fights that leave no mark (Intact)
		if (const bool fighting = player->IsInCombat(); fighting != g_lately.fighting) {
			g_lately.fighting = fighting;
			if (!fighting)
				g_lately.clean = worn.intact ? g_lately.clean + 1 : 0;
		}
		Combat(player);
		if (player->IsInCombat() || now - g_lastLine < std::chrono::duration<float>(s.reactEvery))
			return;
		// the nearest who can see the player, has not spoken of it lately, is a person, and has something to say
		struct Near
		{
			RE::NiPointer<RE::Actor> who;
			float                    away = 0.0f;
		};
		std::vector<Near> near_;
		if (auto pl = RE::ProcessLists::GetSingleton())
			for (auto& h : pl->highActorHandles) {
				auto a = h.get();
				if (!IsPerson(a.get()) || a->IsInCombat() || a->IsHostileToActor(player))
					continue;
				if (const float d = a->GetPosition().GetDistance(player->GetPosition()); d <= s.reactRange)
					near_.push_back({ a, d });
			}
		std::ranges::sort(near_, {}, &Near::away);
		for (auto& [who, away] : near_) {
			const Scene scene = SceneFor(player, who.get(), worn);
			if (Fitting(scene).empty())
				continue;
			// the same person waits, unless they saw it broken and it is mended now
			if (auto it = g_met.find(who->GetFormID()); it != g_met.end() && !scene.fixed && now - it->second.when < std::chrono::duration<float>(s.reactSame))
				continue;
			bool seen = false;
			if (!who->HasLineOfSight(player, seen))
				continue;
			const auto* line = Pick(g_lines, scene, g_said, g_rng);
			if (!line)
				continue;
			g_met[who->GetFormID()] = { now, worn.look };
			Tell(who.get(), *line, scene.role);
			// 0.30.1: as another project does when someone speaks first (SetLookAt): they look at the player
			if (auto* process = who->GetActorRuntimeData().currentProcess) {
				RE::NiPoint3 at = player->GetLookingAtLocation();
				process->SetHeadtrackTarget(who.get(), at);
			}
			return;
		}
	}
}
