#include "display.h"

#include "layout.h"

namespace rainworld {
namespace scene {
using namespace opxy;
using namespace opxy::draw;

constexpr u32 tunnel = 384; ///< Q10 seconds for a trip between the vent and the wall.
constexpr u32 gap = 576;    ///< Shortest chase delay, longer than one vent pulse.

/// SDK control labels have eight characters. The two-row header has room
/// for the full name while the saved parameter keeps its original ID.
constexpr auto headerParameters = [] {
    auto table = params::kTable;
    table.entries[static_cast<u32>(params::Id::Tape)].label = "Saturation";
    return table;
}();

/// The SDK two-row header positions its bars with simple rotations. Keep
/// the text references in place and convert just the eight bar transforms.
struct HeaderView {
    static constexpr u32 node_count = 8, text_count = 16;
    Node nodes[8];
    Text* texts;
    char (*header)[header_capacity];
};

/// Place an authored shape in Q10 room coordinates below the fixed header.
inline void pose(Frame& f, u32 id, i32 x, i32 y, i32 scale = unit, Turn tilt = {unit, 0})
{
    affine(f, id, matrix(Node{x, y, scale, tilt.cos, tilt.sin, 0, Paint::keep}));
}

/// Park invisible nodes out of frame and skip their rendering on hardware.
inline void park(Frame& f, u32 id)
{
    pose(f, id, hidden_x * unit, hidden_y * unit);
    conceal(f, id);
}

/// Set one retained node in local room pixels.
inline void move(Frame& f, u32 id, i32 x, i32 y)
{
    pose(f, id, x * unit, y * unit);
}

/// Use one motionless tableau on load, track switches and reduced motion.
inline void opening(DisplayState& s)
{
    s.route = 0;
    s.time = tunnel + layout::opening;
    s.weather = 0;
    s.delay = gap + 102;
    s.pause = 0;
    s.chooser.state = layout::seed;
    s.elapsed = 0;
    s.backdrop = layout::initial;
    s.ambient = 0;
}

/// Travel time in Q10 seconds between the two vent mouths.
inline u32 crossing(const layout::Route& r)
{
    return r.stops[r.count - 1].at;
}

/// Advance only with an active send. Following distance changes gradually
/// so turning Spread cannot skip a jump or pull the lizard backwards.
inline void advance(DisplayState& s, const EffectScreenInput& input)
{
    const auto v = input.slots();
    const u32 dt = static_cast<u32>(clamp(input.elapsed(), 0, 102));
    // Keep the original full-rate chase pace, independent of Saturation.
    const u32 pace = 23u + (static_cast<u32>(v[1]) >> 27);
    u32 ticks = (dt * pace + 16u) >> 5;
    // Noise's upper half trims the same bright grain, keeping rain speed steady.
    s.weather += ticks * (2u + static_cast<u32>(clamp(v[4] >> 28, 0, 3)));
    // Measure the extra second in active display time, independent of Clock.
    // Only the part of a frame past the pause advances the chase.
    if (s.pause) {
        if (dt <= s.pause) {
            s.pause = static_cast<u16>(s.pause - dt);
            return;
        }
        ticks = ((dt - s.pause) * pace + 16u) >> 5;
        s.pause = 0;
    }
    s.time += ticks;
    const i32 diff = static_cast<i32>(gap) + (v[6] >> 23) - static_cast<i32>(s.delay);
    const i32 limit = static_cast<i32>(ticks >> 2);
    s.delay = static_cast<u16>(static_cast<i32>(s.delay) + clamp(diff, -limit, limit));
    const u32 cycle = crossing(layout::routes[s.route]) + 2 * tunnel + s.delay;
    if (s.time >= cycle) {
        s.time -= cycle;
        s.pause = unit;
        // A nonzero offset in 1..7 excludes the last route even at wraparound.
        static_assert(layout::count == 8, "Expected eight chase routes");
        const u32 offset = 1 + (((s.chooser.nextU32() >> 16) * 7) >> 16);
        s.route = (s.route + offset) & 7;
    }
}

/// Three short pulses chase around the L-shaped conduit. Reverse their order
/// for an arrival. Positions are local pixels relative to the vent grille.
inline void duct(Frame& f, const layout::Stop& vent, u32 time, bool arriving)
{
    const i32 side = vent.x < layout::width / 2 ? -1 : 1;
    for (u32 j = 0; j < 3; ++j) {
        const i32 age = static_cast<i32>(time) - static_cast<i32>(j) * 54;
        if (age < 0 || age >= 276) {
            continue;
        }
        const i32 t = arriving ? 275 - age : age;
        const i32 x = vent.x;
        const i32 y = vent.y - 3;
        const i32 scale = unit - 140 * static_cast<i32>(j);
        if (t < 68) {
            pose(f, 30 + j, x * unit, (y + static_cast<i32>(j) * 3 - 3) * unit, scale + 300);
        } else {
            const i32 travel = (t - 68) * 88;
            const i32 dx = clamp(travel, 0, 10 * unit);
            const i32 dy = clamp(travel - dx, 0, 7 * unit);
            pose(f, 30 + j, x * unit + side * dx, y * unit - dy, scale,
                 dy ? Turn{0, unit} : Turn{unit, 0});
        }
    }
}

/// Draw a tiny animal on a precomputed path, at its own Q10 time. Project
/// both poses and the lizard's eye about the same pivot in Q10 room pixels.
inline void animal(Frame& f, const layout::Route& r, u32 time, bool mouse, i32 boost)
{
    const u32 end = crossing(r);
    if (time < tunnel) {
        duct(f, r.stops[0], time, true);
        return;
    }
    time -= tunnel;
    if (time >= end) {
        if (time < end + tunnel) {
            duct(f, r.stops[r.count - 1], time - end, false);
        }
        return;
    }
    u32 leg = 1;
    while (time >= r.stops[leg].at) {
        ++leg;
    }
    const auto& a = r.stops[leg - 1];
    const auto& b = r.stops[leg];
    const i32 dx = b.x - a.x, dy = b.y - a.y;
    const i32 u = static_cast<i32>(((time - a.at) * b.reciprocal) >> 9);
    // Keep the approach direction while rounding the foot of the pole.
    const bool left = dy && leg > 1 ? (a.x < r.stops[leg - 2].x) : (dx < 0);
    i32 x = a.x * unit + dx * u;
    i32 y = (a.y - 3) * unit + dy * u;
    i32 angle = 0;
    // Rotate to hug the side of a pole. Ease onto it at the junctions.
    if (dy) {
        const i32 edge = clamp((u < 512 ? u : unit - u) * 6, 0, unit);
        const i32 side = (dy < 0) != left ? -1 : 1;
        x += side * edge * 2;
        y += edge * 2;
        angle = side * 900 * edge / unit;
    } else if (b.lift) {
        const i32 height = mouse ? b.lift + boost : b.lift - 3;
        y -= 4 * u * (unit - u) * height / unit;
        angle = (left ? -1 : 1) * (2 * u - unit) * 330 / unit;
    }
    // Compress into the opening in the final 10 pixels, nose first.
    const u32 distance = time < end - time ? time : end - time;
    const i32 scale = distance >= 156 ? unit : 244 + static_cast<i32>(distance) * 5;
    const u32 stride = b.lift ? 0u : (time >> (mouse ? 6 : 7)) & 3u;
    const u32 id = (mouse ? 20u : 12u) + (left ? 4u : 0u) + stride;
    const auto tilt = rotation(angle);
    pose(f, id, x, y, scale, tilt);
    if (!mouse) {
        const u32 eye = left ? 29 : 28;
        pose(f, eye, x, y, scale, tilt);
    }
}

/// Seven clear seconds and one second of crossfade, both in Q10 display
/// time. Only the chase and the weather depend on the input meter.
constexpr u32 hold = 7 * unit, period = hold + unit;

/// Advance one room and wrap Dynamo back to Chainwell.
inline u32 nextBackdrop(u32 n)
{
    return n + 1 == layout::backgrounds ? 0 : n + 1;
}

/// Smoothstep over one second. A Q10 fraction maps to a byte of opacity.
inline u32 fade(u32 t)
{
    const u32 eased = (t * t * (3 * unit - 2 * t) + (1u << 19)) >> 20;
    return (eased * 255 + unit / 2) >> 10;
}

/// Set opacity on the authored shapes of one room. Room zero is the
/// permanent base. Once a layer is fully opaque, retain that paint so the
/// native renderer can skip its per-shape color lookups during the hold.
inline void layer(Frame& f, u32 room, u32 alpha)
{
    static_assert(Frame::rgba && Frame::palette_count == 0, "Room fades need direct paint");
    static_assert(sizeof(layout::scenery) / sizeof(layout::scenery[0]) ==
                      layout::rain - layout::layers[0],
                  "Missing room paint");
    if (!room) {
        return;
    }
    const u32 start = layout::layers[room], end = layout::layers[room + 1];
    const auto& sky = f.nodes[start];
    if (alpha == 255 && sky.paint == Paint::keep) {
        return;
    }
    const bool retain = alpha == 255 && (sky.shade >> 24) == 255;
    for (u32 id = start; id < end; ++id) {
        if (!alpha) {
            park(f, id);
            continue;
        }
        move(f, id, 0, 0);
        if (!retain) {
            const auto ink = layout::scenery[id - layout::layers[0]];
            rgba(f, id, color(ink.gray, ink.gray, ink.gray, static_cast<u8>(alpha)),
                 ink.stroke ? Paint::rgba_stroke : Paint::rgba_fill);
        }
    }
}

/// Animate Outfall behind the gantries, using the 16-second Q10 display
/// clock. Keep each node's paint so the whole waterfall fades with the room.
inline void water(Frame& f, u32 clock)
{
    if (f.nodes[layout::outlets[0].first].paint == Paint::hidden) {
        return;
    }
    constexpr i32 lip = 57 * unit, pool = 110 * unit;
    for (const auto& outlet : layout::outlets) {
        const i32 center = outlet.x * unit;
        const u32 time = clock + static_cast<u32>(outlet.x) * 37u;
        // Integer cycles per 16 seconds make the clock wrap seamless.
        auto phase = [time](u32 i, u32 cycles) {
            return static_cast<i32>(((time * cycles + i * 6353u) & 16383u) >> 4);
        };
        auto place = [&](u32 offset, Matrix transform) {
            const u32 id = outlet.first + offset;
            const auto& node = f.nodes[id];
            affine(f, id, transform, node.shade, node.paint);
        };
        // Sway the long folds about the lip without shifting the grate.
        for (u32 i = 0; i < 2; ++i) {
            const i32 t = phase(i, 13 + 4 * i);
            const i32 shear = (t * (unit - t) >> 12) - 32;
            place(i, {unit, 0, shear, unit, center, lip});
        }
        // Stretch the four-pixel glints as they accelerate. Trim both ends
        // at the lip and foam so a new glint never pops into view.
        for (u32 i = 0; i < 8; ++i) {
            const i32 t = phase(i, 19 + ((i * 5) & 7));
            const i32 head = lip + 30 * t + (48 * t * t >> 10);
            const i32 top = clamp(head - 7 * unit - 10 * t, lip, pool);
            const i32 height = clamp((clamp(head, lip, pool) - top) / 4, 1, 5 * unit);
            const i32 lane = static_cast<i32>(i) * 4 - 14;
            const i32 x = center + lane * (unit + (top - lip) / 128);
            place(2 + i, {unit, 0, lane * height / 128, height, x, top});
        }
        // Small ballistic arcs over the two shoulders of the impact.
        for (u32 i = 0; i < 4; ++i) {
            const i32 t = phase(i, 27 + 3 * i);
            const i32 arc = clamp(t * (unit - t) >> 8, 1, unit);
            const i32 side = (i & 1) ? 1 : -1;
            const i32 x = center + side * (14 * unit + t * (i < 2 ? 20 : 13));
            const i32 y = pool - arc * (i < 2 ? 14 : 10);
            place(10 + i, {arc, 0, 0, arc, x, y});
        }
        // Let each crest rise just above the lower platform at y=105.
        for (u32 i = 0; i < 3; ++i) {
            const i32 t = phase(i, 23 + 5 * i);
            const i32 swell = unit + (t * (unit - t) >> 9);
            const i32 x = center + (i == 0 ? -15 : i == 1 ? 15 : 0) * unit;
            place(14 + i, {unit, 0, 0, swell, x, 118 * unit});
        }
    }
}

/// Display callback only. The next room is opaque underneath the fading
/// one. From Chainwell, fade Drydock in above the fixed base instead.
inline void background(DisplayState& s, Frame& f, u32 dt, bool reset)
{
    if (reset) {
        for (u32 j = 1; j < layout::backgrounds; ++j) {
            layer(f, j, 0);
        }
    }
    s.elapsed += dt;
    s.ambient = (s.ambient + dt) & 16383;
    if (s.elapsed >= period) {
        layer(f, s.backdrop, 0);
        s.elapsed -= period;
        s.backdrop = nextBackdrop(s.backdrop);
    }
    if (s.elapsed <= hold) {
        layer(f, s.backdrop, 255);
    } else {
        const u32 progress = fade(s.elapsed - hold);
        const u32 next = nextBackdrop(s.backdrop);
        if (s.backdrop) {
            layer(f, next, 255);
            layer(f, s.backdrop, 255 - progress);
        } else {
            layer(f, next, progress);
        }
    }
    water(f, s.ambient);
    // Rotate about the fixed hub without replacing the current opacity.
    auto& rotor = f.nodes[layout::rotor];
    if (rotor.paint != Paint::hidden) {
        const auto turn = rotation(static_cast<i32>(s.ambient * 3600u >> 14));
        affine(f, layout::rotor,
               {turn.cos, -turn.sin, turn.sin, turn.cos, layout::fanX * unit, layout::fanY * unit},
               rotor.shade, rotor.paint);
    }
}

/// Alias controls 0..32 streaks. Far droplets descend at a lower rate.
/// No static strokes remain in the artwork. The rain stays behind the rails.
inline void rainfall(Frame& f, const DisplayState& s, i32 alias)
{
    static_assert(Frame::node_count == layout::rain + 32, "Rain binding mismatch");
    const u32 count = alias > 0 ? 1u + ((static_cast<u32>(alias) - 1u) >> 26) : 0;
    for (u32 i = 0; i < 32; ++i) {
        if (i >= count) {
            park(f, layout::rain + i);
            continue;
        }
        const u32 clock = (i & 1u) ? (s.weather >> 1) : s.weather;
        const u32 phase = clock + i * 741u + 47u * i * i;
        const i32 drift =
            static_cast<i32>(((phase >> 11) * 31u + i * 103u) % (layout::width - 64u));
        const i32 x = 36 + drift - static_cast<i32>((phase & 2047u) >> 7);
        const i32 y = 1 + static_cast<i32>(((phase & 2047u) * 105u) >> 11);
        move(f, layout::rain + i, x, y);
    }
    for (u32 i = 0; i < 2; ++i) {
        const u32 age = (s.weather + 397 * i) & 1023u;
        if (count > 8 + i * 12 && age < 248) {
            pose(f, 8 + i, (124 + static_cast<i32>(i) * 78) * unit, 121 * unit,
                 400 + static_cast<i32>(age) * 5);
        } else {
            park(f, 8 + i);
        }
    }
}

/// Keep both animals on the same path through each scenery change.
inline void chase(Frame& f, const DisplayState& s, const EffectScreenInput& input)
{
    rainfall(f, s, input.slots()[0]);
    for (u32 i = 0; i < 2; ++i) {
        const i32 x = 119 + static_cast<i32>(((s.weather >> 1) + i * 1024u) & 2047u) / 30;
        move(f, 10 + i, x, 119 + static_cast<i32>(i) * 5);
    }
    for (u32 id = 12; id < layout::layers[0]; ++id) {
        park(f, id);
    }
    if (s.pause) {
        return;
    }
    const auto& route = layout::routes[s.route];
    animal(f, route, s.time, true, input.slots()[7] >> 29);
    if (s.time >= s.delay) {
        animal(f, route, s.time - s.delay, false, 0);
    }
}
} // namespace scene

/// Reset only the GUI clocks. The effect and its random stream are independent.
inline void display_reset(DisplayState& s)
{
    s.header.reset();
    scene::opening(s);
}

/// The OP-XY and the SDK browser both call this same 480 x 220 page.
inline void display(DisplayState& s, const opxy::EffectScreenInput& input, Frame& f)
{
    using namespace opxy;
    using namespace opxy::draw;
    const bool reset = !s.header.initialized || s.header.track != input.track().firmwareIndex() ||
                       (input.reducedMotion() && (s.elapsed || s.backdrop != layout::initial));
    if (reset || input.reducedMotion()) {
        scene::opening(s);
    }
    scene::HeaderView view{{}, f.texts, f.header};
    ui::ParameterHeader<scene::headerParameters>(s.header).draw(input, view, 0u);
    for (u32 j = 0; j < 8; ++j) {
        affine(f, j, matrix(view.nodes[j]));
    }
    const bool playing = input.audio.words.size() && input.audio.words[0] != 0;
    if (playing && !input.reducedMotion()) {
        scene::advance(s, input);
    }
    const u32 dt = input.reducedMotion() ? 0u : static_cast<u32>(clamp(input.elapsed(), 0, 102));
    scene::background(s, f, dt, reset);
    scene::chase(f, s, input);
}
} // namespace rainworld
