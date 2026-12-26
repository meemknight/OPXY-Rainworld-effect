#include "../display.cpp"

#include <opxy/ui/AudioTransport.hpp>

#include "../fx.cpp"

#include <cstdio>
#include <cstring>

using namespace opxy;
using namespace rainworld;

static int fail(const char* why)
{
    std::puts(why);
    return 1;
}

/// Exercise the real effect overload at 44.1 kHz. The new meter must be
/// inaudible, react to either channel and settle on silence, even at Mix 0.
static bool activity()
{
    static i32 first[buffer_words], second[buffer_words];
    State a{}, b{};
    u32 held = 0;
    AudioContext audio(14, &held, 1);
    i32 l[64], r[64], ll[64], rr[64], p[8];
    for (unsigned i = 0; i < 8; ++i) {
        p[i] = params::kTable[i].defaultWord;
    }
    for (unsigned n = 0; n < 360; ++n) {
        if (n == 120) {
            p[3] = 0;
        }
        if (n == 245) {
            p[3] = p[4] = 0x7fffffff;
        }
        for (unsigned i = 0; i < 64; ++i) {
            l[i] = ll[i] = n == 1 ? -0x20000000 : 0;
            r[i] = rr[i] = n == 230 ? 0x30000000 : 0;
        }
        process(a, {first, buffer_words}, l, r, p);
        process(b, {second, buffer_words}, ll, rr, p, audio);
        if (bool(held) != ((n >= 1 && n < 81) || (n >= 230 && n < 310))) {
            return false;
        }
        for (unsigned i = 0; i < 64; ++i) {
            if (l[i] != ll[i] || r[i] != rr[i]) {
                return false;
            }
        }
    }
    return true;
}

/// From the last tick of the outgoing pulse, count a full extra second
/// before the next arrival. Exercise both chase speeds and partial frames.
static bool ventPause(DisplayState state, Frame& frame, draw::AudioInput input, bool fast)
{
    input.elapsed = fast ? 31 : 32;
    input.slots[1] = fast ? 0x7fffffff : 0;
    input.slots[6] = state.delay == scene::gap ? 0 : 0x7fffffff;
    state.time = scene::crossing(layout::routes[state.route]) + 2 * scene::tunnel + state.delay - 1;
    const EffectScreenInput page{input, false, ScreenAudio::read<1>(input), {}, {}};
    scene::advance(state, page);
    const auto start = state.time;
    for (u32 t = 0; t < draw::unit; t += input.elapsed) {
        scene::chase(frame, state, page);
        for (u32 id = 12; id < layout::layers[0]; ++id) {
            if (frame.nodes[id].paint != draw::Paint::hidden) {
                return false;
            }
        }
        const auto rain = state.weather;
        scene::advance(state, page);
        if (state.weather == rain) {
            return false;
        }
    }
    scene::chase(frame, state, page);
    // At 31 ticks per frame, the last frame has 30 ticks left at 38/32 speed.
    return frame.nodes[30].paint != draw::Paint::hidden && state.time == start + (fast ? 36 : 0);
}

/// Test every route independently of the random order. Timings include
/// both duct passages, across light and heavy effect settings.
static bool traverse(DisplayState& state, Frame& frame, draw::AudioInput& input)
{
    auto shown = [&](u32 id) {
        return frame.nodes[id].x != draw::hidden_x * draw::unit;
    };
    auto visible = [&](u32 start, u32 n) {
        u32 count = 0;
        for (u32 j = start; j < start + n; ++j) {
            count += shown(j);
        }
        return count;
    };
    for (u32 route = 0; route < layout::count; ++route) {
        const auto& path = layout::routes[route];
        const u32 end = scene::crossing(path);
        state.route = route;
        state.delay = scene::gap + (route % 2 ? 255 : 0);
        input.slots[7] = route % 2 ? 0x7fffffff : 0;
        bool climbed = false, jumped = false;
        for (u32 i = 1; i < path.count; ++i) {
            const auto& a = path.stops[i - 1];
            const auto& b = path.stops[i];
            if (a.at >= b.at || ((a.x == b.x) == (a.y == b.y))) {
                return false;
            }
            climbed |= a.x == b.x;
            jumped |= b.lift > 0;
        }
        if (!climbed || !jumped) {
            return false;
        }
        if (!ventPause(state, frame, input, false) || !ventPause(state, frame, input, true)) {
            return false;
        }
        for (u32 t = 0; t < end + scene::tunnel * 2 + state.delay; t += 7) {
            state.time = t;
            scene::chase(frame, state,
                         EffectScreenInput{input, false, ScreenAudio::read<1>(input), {}, {}});
            if (!draw::valid(frame)) {
                return false;
            }
            const auto body = [&](u32 start) {
                return t >= start + scene::tunnel && t < start + scene::tunnel + end;
            };
            const auto pulse = [&](u32 start) {
                return (t >= start && t < start + scene::tunnel) ||
                       (t >= start + scene::tunnel + end && t < start + 2 * scene::tunnel + end);
            };
            if (visible(12, 8) != body(state.delay) || visible(20, 8) != body(0) ||
                visible(28, 2) != body(state.delay) ||
                (visible(30, 3) > 0) != (pulse(0) || pulse(state.delay))) {
                return false;
            }
            for (u32 i = 8; i < layout::layers[0]; ++i) {
                if (!shown(i)) {
                    continue;
                }
                const auto& v = frame.nodes[i];
                const i32 x = v.x / draw::unit, y = v.y / draw::unit;
                if (x < 2 || x > layout::width - 3 || y < 2 || y > layout::height - 3) {
                    return false;
                }
                if (i >= 12 && i < 28) {
                    const i32 half = i < 20 ? 15 : 10;
                    if (x < half || x > layout::width - half || y > layout::height - half) {
                        return false;
                    }
                    // Bound the rotated silhouette in Q10 room coordinates.
                    // Include the tail, ears and outline even at maximum lift.
                    const i32 extent = (v.c < 0 ? -v.c : v.c) * half + (v.d < 0 ? -v.d : v.d) * 5;
                    if (v.y < extent || v.y + extent > layout::height * draw::unit) {
                        return false;
                    }
                }
            }
        }
        for (u32 i = 0; i < path.count; ++i) {
            const auto& stop = path.stops[i];
            if (i == 0 || i == path.count - 1) {
                if (stop.x != 19 && stop.x != layout::width - 19) {
                    return false;
                }
                continue;
            }
            state.time = scene::tunnel + stop.at;
            scene::chase(frame, state,
                         EffectScreenInput{input, false, ScreenAudio::read<1>(input), {}, {}});
            for (u32 j = 20; j < 28; ++j) {
                if (!shown(j)) {
                    continue;
                }
                if (frame.nodes[j].x != stop.x * draw::unit ||
                    frame.nodes[j].y != (stop.y - 3) * draw::unit) {
                    return false;
                }
            }
        }
    }
    return true;
}

/// The first room is permanently painted. Each other room covers it with
/// one complete layer during the seven-second hold.
static bool scenery(const Frame& frame, u32 room)
{
    for (u32 j = 1; j < layout::backgrounds; ++j) {
        for (u32 i = layout::layers[j]; i < layout::layers[j + 1]; ++i) {
            if ((frame.nodes[i].paint != draw::Paint::hidden) != (j == room)) {
                return false;
            }
        }
    }
    return true;
}

int main()
{
    if (!activity()) {
        return fail("Display activity altered audio or failed to settle");
    }
    DisplayState state{};
    Frame frame{};
    draw::AudioInput input{};
    display_reset(state);
    input.track = 14;
    input.elapsed = 32;
    input.audio_count = 1;
    for (unsigned i = 0; i < 8; ++i) {
        input.slots[i] = params::kTable[i].defaultWord;
    }
    for (unsigned i = 0; i < 4; ++i) {
        input.shown[i] = i;
    }
    auto render = [&]() {
        display(state, EffectScreenInput{input, false, ScreenAudio::read<1>(input), {}, {}}, frame);
        return draw::valid(frame);
    };
    const auto still = scene::tunnel + layout::opening;
    if (!render() || state.time != still || frame.nodes[0].y != 0) {
        return fail("Unexpected motion on silent send");
    }
    if (std::strcmp(frame.texts[9].chars, "saturation") != 0) {
        return fail("Inactive Saturation title is incomplete");
    }
    for (u32 level = 0; level <= 32; ++level) {
        input.slots[0] = level == 32 ? 0x7fffffff : static_cast<i32>(level << 26);
        if (!render() || (!level && (frame.nodes[8].paint != draw::Paint::hidden ||
                                     frame.nodes[9].paint != draw::Paint::hidden))) {
            return fail("Invalid rain frame or splashes at Alias zero");
        }
        for (u32 i = 0; i < 32; ++i) {
            if ((frame.nodes[layout::rain + i].paint != draw::Paint::hidden) != (i < level)) {
                return fail("Alias did not set the expected rain density");
            }
        }
    }
    input.slots[0] = 0;
    // Exercise every switch with no audio snapshot, checking the retained
    // opacity as well as which layers are active on either side of the fade.
    display_reset(state);
    input.audio_count = 0;
    u32 opacity[Frame::node_count]{};
    u32 falling[2]{}, splashing[2]{}, swelling[2]{};
    for (u32 tick = 1; tick <= 6 * 256; ++tick) {
        i32 before[2][3]{};
        for (u32 i = 0; i < 2; ++i) {
            const auto* stream = frame.nodes + layout::outlets[i].first;
            before[i][0] = stream[2].y;
            before[i][1] = stream[10].y;
            before[i][2] = stream[14].d;
        }
        if (!render() || state.time != still || state.weather || state.route) {
            return fail("Idle animation moved the chase or rain");
        }
        const u32 room = (layout::initial + tick / 256) % 6, at = tick % 256;
        if (state.backdrop != room || state.elapsed != at * 32) {
            return fail("Wrong idle room timing");
        }
        const u32 next = (room + 1) % 6;
        const u32 fade = at > 224 ? scene::fade((at - 224) * 32) : 0;
        if (at == 240 && fade != 128) {
            return fail("Wrong halfway opacity");
        }
        // Even with a silent send and Alias zero, both grates should flow
        // through the hold and fade. A receding tail stays inside its sheet.
        if (room == 2 && at > 0 && fade < 255) {
            for (u32 i = 0; i < 2; ++i) {
                const auto* stream = frame.nodes + layout::outlets[i].first;
                falling[i] += stream[2].y > before[i][0];
                splashing[i] += stream[10].y != before[i][1];
                swelling[i] += stream[14].d != before[i][2];
                for (u32 j = 2; j < 10; ++j) {
                    if (stream[j].y < 57 * draw::unit || stream[j].d < 1 ||
                        stream[j].y + 4 * stream[j].d > 110 * draw::unit + 4) {
                        return fail("Water crossed the grate or pool");
                    }
                }
            }
        }
        for (u32 j = 1; j < layout::backgrounds; ++j) {
            const u32 want = j == room                 ? 255 - fade
                             : (j == next && at > 224) ? (room ? 255 : fade)
                                                       : 0;
            for (u32 id = layout::layers[j]; id < layout::layers[j + 1]; ++id) {
                const auto& node = frame.nodes[id];
                if (node.paint == draw::Paint::hidden) {
                    opacity[id] = 0;
                } else if (node.paint != draw::Paint::keep) {
                    const auto ink = layout::scenery[id - layout::layers[0]];
                    if (node.paint !=
                            (ink.stroke ? draw::Paint::rgba_stroke : draw::Paint::rgba_fill) ||
                        (node.shade & 0xffffffu) != ink.gray * 0x010101u) {
                        return fail("Crossfade changed authored paint");
                    }
                    opacity[id] = node.shade >> 24;
                }
                if (opacity[id] != want) {
                    return fail("Wrong layer opacity during idle cycle");
                }
            }
        }
    }
    for (u32 i = 0; i < 2; ++i) {
        if (falling[i] < 128 || splashing[i] < 200 || swelling[i] < 200) {
            return fail("Outfall stopped flowing during silence");
        }
    }
    input.slots[0] = params::kTable[0].defaultWord;
    for (u32 t = 1; t <= draw::unit; ++t) {
        if (scene::fade(t) < scene::fade(t - 1) || scene::fade(t) > 255) {
            return fail("Non-monotonic opacity");
        }
    }
    // Cutting the input in the middle of a dissolve only stops the animals.
    state.elapsed = scene::hold + 360;
    input.audio_count = 1;
    input.audio_words[0] = 80;
    if (!render()) {
        return fail("Invalid active dissolve");
    }
    const auto frozen = state.time;
    input.audio_words[0] = 0;
    if (!render() || state.elapsed != scene::hold + 424 || state.time != frozen) {
        return fail("Audio stop interrupted the crossfade");
    }
    input.audio_words[0] = 80;
    if (!traverse(state, frame, input)) {
        return fail("Broken route, pose or vent transition");
    }
    display_reset(state);
    u32 changes = 0, visited = 1;
    u32 rooms = 0;
    bool turning = false;
    for (unsigned k = 0; k < 7200; ++k) {
        input.slots[6] = k % 180 < 90 ? 0 : 0x7fffffff;
        const u32 previous = state.route, at = state.time;
        const u32 oldRoom = state.backdrop;
        const i32 oldAngle = frame.nodes[layout::rotor].b;
        if (!render()) {
            return fail("Invalid live frame");
        }
        if (state.backdrop != oldRoom && state.backdrop != scene::nextBackdrop(oldRoom)) {
            return fail("Room changed out of sequence");
        }
        if (state.elapsed <= scene::hold) {
            rooms |= 1u << state.backdrop;
            if (!scenery(frame, state.backdrop)) {
                return fail("Wrong room before transition");
            }
            if (state.backdrop == 5) {
                const auto& fan = frame.nodes[layout::rotor];
                if (fan.x != layout::fanX * draw::unit || fan.y != layout::fanY * draw::unit) {
                    return fail("Dynamo fan moved off its hub");
                }
                turning |= oldRoom == 5 && fan.b != oldAngle;
            }
        }
        if (state.time < at) {
            if (state.route == previous || state.route >= layout::count) {
                return fail("Repeated or invalid route");
            }
            ++changes;
            visited |= 1u << state.route;
        }
    }
    if (changes < 20 || visited != 255) {
        return fail("Expected all eight routes during playback");
    }
    if (rooms != 63 || !turning) {
        return fail("Missing room or stationary fan");
    }
    for (unsigned i = 0; i < 4; ++i) {
        input.shown[i] = i + 4;
    }
    // Both rows of controls stay in the top 38 pixels, even mid-switch.
    for (unsigned tick = 0; tick < 8; ++tick) {
        if (!render() || state.header.page != 1) {
            return fail("Header did not switch pages");
        }
        for (i32 col = 0; col < 8; ++col) {
            const auto& bar = frame.nodes[col];
            if (bar.x != col * 60 * draw::unit || bar.y < 0 ||
                bar.y > (layout::headerHeight - 20) * draw::unit) {
                return fail("Header overlaps the game");
            }
        }
    }
    if (frame.nodes[0].y != 18 * draw::unit) {
        return fail("The second parameter row did not settle");
    }
    if (std::strcmp(frame.texts[1].chars, "saturation") != 0) {
        return fail("Active Saturation title is incomplete");
    }
    input.audio_count = 0;
    const auto stopped = state.time;
    if (!render() || state.time != stopped) {
        return fail("Empty snapshot must stop the chase");
    }
    input.audio_count = 1;
    input.reduced_motion = 1;
    if (!render() || state.time != still || state.route || state.pause || state.weather ||
        state.ambient || state.elapsed || !scenery(frame, layout::initial)) {
        return fail("Reduced motion must restore the still pose");
    }
    return 0;
}
