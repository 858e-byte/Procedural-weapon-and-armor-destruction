// Procedural Armor Destruction, VR edition - our small CSV reader (extern/rapidcsv-mini) on the real VR Address Library, asked the way
// CommonLibSSE-NG asks (src/REL/IDDB.cpp). GPL-3.0-or-later.   address_test.exe version-1-4-15-0.csv
#include "../../../extern/rapidcsv-mini/rapidcsv.h"

#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <format>
#include <fstream>
#include <map>
#include <sstream>
#include <string>
#include <unordered_map>

#include "../../src/LibraryCore.h"

int main(int a_n, char** a_v)
{
	if (a_n < 2)
		return 2;
	rapidcsv::Document in(a_v[1]);
	const auto         count = in.GetCell<std::size_t>(0, 0);
	const auto         version = in.GetCell<std::string>(1, 0);
	std::map<std::size_t, unsigned long> all;
	for (std::size_t i = 1; i < in.GetRowCount(); ++i)
		all[in.GetCell<std::size_t>(0, i)] = std::stoul(in.GetCell<std::string>(1, i), nullptr, 16);
	bool ok = version == "0.194.0" && in.GetRowCount() == count + 1 && all[15757] == 0x1e7280 && all[15576] == 0x1de820;
	// the check of the mod's start: this library is accepted; an older one, a cut one, none at all or a damaged one is refused
	const auto check = [](const std::string& a) { std::istringstream in2(a); return PAD::Vr::CheckLibrary(in2); };
	std::string whole = [&] { std::ifstream f(a_v[1]); std::stringstream b; b << f.rdbuf(); return b.str(); }();
	const auto  good = check(whole);
	std::string old = whole, moved = whole;
	const auto  at = whole.find("\n15757,") + 1;
	old.erase(at, whole.find('\n', at) + 1 - at);
	moved.replace(at, whole.find('\n', at) - at, "15757,01234567");
	const auto o = check(old), m = check(moved);
	const auto say = [&](const char* a_what, bool a_good) { std::printf("%s %s\n", a_good ? "ok " : "BAD", a_what); ok = ok && a_good; };
	say("the right library is accepted", good.version == "0.194.0" && good.read == count && good.missing.empty() && good.moved.empty());
	std::printf("    version [%s], %zu read, missing [%s], moved [%s]\n", good.version.c_str(), good.read, good.missing.c_str(), good.moved.c_str());
	say("one id missing: named", o.missing == " 15757" && o.moved.empty());
	say("one address changed: accepted and named", m.missing.empty() && m.moved.starts_with(" 15757 (0x1234567"));
	say("cut in the middle, empty, or not a library: refused", !check(whole.substr(0, whole.size() / 2)).missing.empty() && !check("").missing.empty() && !check("<html>\n,,\nabc\n").missing.empty());
	std::printf("version %s, %zu announced, %zu read, 15757 at %lx, 15576 at %lx\n%s\n", version.c_str(), count, in.GetRowCount() - 1, all[15757], all[15576], ok ? "ALL OK" : "BAD");
	return ok ? 0 : 1;
}
