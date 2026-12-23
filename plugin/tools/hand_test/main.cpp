// Procedural Armor Destruction, VR edition - blows on the anvil with one's own hands (src/HandCore.h), on made-up movements. GPL-3.0-or-later
#include "../../src/HandCore.h"

#include <cstdio>
#include <functional>
#include <numbers>

using namespace PAD::HandCore;
static int  bad = 0;
static void Is(bool a_ok, const char* a_what, int a_n)
{
	std::printf("%s %s (%d)\n", a_ok ? "ok  " : "BAD ", a_what, a_n);
	bad += !a_ok;
}
// blows felt while the hand follows a_way for a_long seconds, looked at a_hz times a second
static int Count(const std::function<Point(float)>& a_way, float a_long, float a_hz, float a_reach = kBare)
{
	Hand h;
	int  n = 0;
	for (float t = 0; t < a_long; t += 1.0f / a_hz)
		n += h.Look(a_way(t), 1.0f / a_hz, a_reach).has_value();
	return n;
}
int main()
{
	constexpr float tau = 2.0f * std::numbers::pi_v<float>;
	// up slowly, down fast, stopped by the anvil: one a second, 45 units high
	const auto hammer = [](float a_x, float a_low) {
		return [=](float t) {
			const float p = t - std::floor(t);
			return Point{ a_x, 0.0f, a_low + 45.0f * (p < 0.6f ? p / 0.6f : p < 0.8f ? 1.0f - (p - 0.6f) / 0.2f : 0.0f) };
		};
	};
	for (float hz : { 30.0f, 40.0f, 72.0f, 90.0f, 144.0f })
		if (const int n = Count(hammer(10, 5), 10.0f, hz); n != 10)
			Is(false, "ten blows in ten seconds, whatever the headset's pace", n);
	Is(true, "ten blows in ten seconds, whatever the headset's pace", 10);
	int n = Count(hammer(10, 60), 6.0f, 90.0f);
	Is(n == 6, "the hand high, a hammer in it", n);
	n = Count(hammer(80, 20), 6.0f, 90.0f);
	Is(n == 0, "an empty hand beside the anvil strikes nothing", n);
	n = Count(hammer(80, 20), 6.0f, 90.0f, kArmed);
	Is(n == 6, "a sword held from there does", n);
	n = Count(hammer(10, 130), 6.0f, 90.0f);
	Is(n == 0, "blows in the air above it: none", n);
	n = Count([=](float t) { return Point{ 5, 0, 30 + 20 * std::cos(tau * 0.3f * t) }; }, 20.0f, 90.0f);
	Is(n == 0, "a hand that goes gently up and down: none", n);
	n = Count([=](float t) { return Point{ 5 + 1.0f * std::sin(tau * 9 * t), 0, 20 + 0.8f * std::cos(tau * 11 * t) }; }, 20.0f, 90.0f);
	Is(n == 0, "a hand that shakes: none", n);
	n = Count([](float t) { return Point{ 5, 0, t < 1.0f ? 20.0f : 900.0f - 880.0f * (t >= 2.0f) }; }, 3.0f, 90.0f);
	Is(n == 0, "the tracking jumps away and back: none", n);
	n = Count([=](float t) { return Point{ 40 * std::sin(tau * t), 0, 20 }; }, 10.0f, 90.0f);
	Is(n == 0, "a hand waved flat over the anvil: none", n);
	Hand h;
	h.Look({ 0, 0, 80 }, 0.01f, kBare);
	h.Look({ 0, 0, std::nanf("") }, 0.01f, kBare);
	Is(!h.Look({ 0, 0, 10 }, 0.01f, kBare), "a place that is no number: forgotten", 0);
	std::printf("%s\n", bad ? "BAD" : "ALL OK");
	return bad != 0;
}
