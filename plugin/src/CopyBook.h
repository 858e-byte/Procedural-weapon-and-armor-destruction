// Procedural Armor Destruction - which copy of an item has which wear (0.20.0; plan 2, points 31 and 25). No game code: the plugin
// (Wear.cpp) and tools\copy_test compile this file.
// Copyright (C) 2026 nozarashi001
// SPDX-License-Identifier: GPL-3.0-or-later
//
// Up to the 0.19.0 the wear was kept by (person, kind of piece): two iron cuirasses of the same person shared it, and a piece
// looted from an enemy was whole. The game can give a number to one copy (ExtraUniqueID: the inventory that gave it, and a
// number in it) and says when that number changes, when the item goes to another inventory. Here: the state of the piece being
// worn stays where all the rest of the plugin looks for it (a_worn, by person and kind); the other copies' wait in "bag", by
// number.
#pragma once

#include <algorithm>
#include <cstdint>
#include <map>
#include <utility>

namespace PAD::CopyBook
{
	using Id = std::uint64_t;  // the inventory's form id, then 16 bits of number; 0: none
	inline constexpr Id            Make(std::uint32_t a_base, std::uint16_t a_number) { return a_number ? (static_cast<Id>(a_base) << 16) | a_number : 0; }
	inline constexpr std::uint32_t Base(Id a_id) { return static_cast<std::uint32_t>(a_id >> 16); }
	inline constexpr std::uint16_t Number(Id a_id) { return static_cast<std::uint16_t>(a_id & 0xFFFF); }

	using Key = std::pair<std::uint32_t, std::uint32_t>;  // person, kind of piece

	enum class Change
	{
		kNone,    // the state there is that of the copy worn
		kTagged,  // it had no number: it has now
		kOther,   // another copy's state was brought in
		kWhole    // the copy worn has no wear: the state that was there went to the bag
	};

	// S has a member "Id copy"
	template <class S>
	struct Bag
	{
		struct Kept
		{
			std::uint32_t form = 0;
			std::uint64_t order = 0;  // the higher, the later put in
			S             state;
		};
		std::map<Id, Kept> bag;
		std::uint64_t      order = 0;

		void Put(Id a_id, std::uint32_t a_form, S a_state)
		{
			if (!a_id)
				return;
			a_state.copy = a_id;
			bag[a_id] = { a_form, ++order, std::move(a_state) };
		}

		// a_actor wears the copy a_id (0: one without a number) of a_form: a_worn[{a_actor, a_form}] becomes its state, or goes
		Change Match(std::map<Key, S>& a_worn, std::uint32_t a_actor, std::uint32_t a_form, Id a_id)
		{
			const Key  key{ a_actor, a_form };
			auto       it = a_worn.find(key);
			const bool had = it != a_worn.end();
			if (had) {
				if (it->second.copy == a_id)
					return Change::kNone;
				if (!it->second.copy && !bag.contains(a_id)) {
					it->second.copy = a_id;  // a save of before, or a state just made
					return Change::kTagged;
				}
				Put(it->second.copy, a_form, std::move(it->second));
				a_worn.erase(it);
			}
			if (a_id) {
				if (auto b = bag.find(a_id); b != bag.end() && b->second.form == a_form) {
					a_worn[key] = std::move(b->second.state);
					bag.erase(b);
					return Change::kOther;
				}
				// the number did not change hands with the item: its state is still with the one who wore it
				for (auto o = a_worn.begin(); o != a_worn.end(); ++o)
					if (o->first.second == a_form && o->second.copy == a_id && o->first != key) {
						S s = std::move(o->second);
						a_worn.erase(o);
						a_worn[key] = std::move(s);
						return Change::kOther;
					}
			}
			return had ? Change::kWhole : Change::kNone;
		}

		// the game gave a copy another number (it went to another inventory). True: we knew it
		bool Renamed(std::map<Key, S>& a_worn, Id a_old, Id a_new)
		{
			if (!a_old || a_old == a_new)
				return false;
			if (auto b = bag.find(a_old); b != bag.end()) {
				if (a_new) {
					auto k = std::move(b->second);
					bag.erase(b);
					k.state.copy = a_new;
					bag[a_new] = std::move(k);
				}
				return true;
			}
			for (auto o = a_worn.begin(); o != a_worn.end(); ++o)
				if (o->second.copy == a_old) {
					if (a_new && Base(a_new) == o->first.first) {
						o->second.copy = a_new;
						return true;
					}
					const auto form = o->first.second;
					S          s = std::move(o->second);
					a_worn.erase(o);
					Put(a_new ? a_new : a_old, form, std::move(s));
					return true;
				}
			return false;
		}

		// a_mine(id): never forgotten. Of the others, at most a_most, the latest
		template <class F>
		void Trim(std::size_t a_most, F&& a_mine)
		{
			std::size_t others = 0;
			for (auto& [id, k] : bag)
				others += a_mine(id) ? 0 : 1;
			while (others > a_most) {
				auto old = bag.end();
				for (auto it = bag.begin(); it != bag.end(); ++it)
					if (!a_mine(it->first) && (old == bag.end() || it->second.order < old->second.order))
						old = it;
				if (old == bag.end())
					break;
				bag.erase(old);
				--others;
			}
		}
	};
}
