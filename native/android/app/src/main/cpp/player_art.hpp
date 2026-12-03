#pragma once

#include <algorithm>
#include <cstdint>
#include <cstring>
#include <initializer_list>

namespace rainlight {
namespace player_art_detail {

// The exporter crops 66x59 scene pixels at 3x. All pose keys below are in scene
// pixels relative to that crop, with the original mask, grip and lantern above
// the join at row 33 (light anchor 57,23).
constexpr int zoom = 3;
constexpr int width = 66 * zoom;
constexpr int height = 59 * zoom;
constexpr int join = 33;
constexpr int hem = 47;     // End of clean cloak; below this the idle boots emerge.
constexpr int cloakW = 44;  // Stops before the staff.

struct Point { int x, y; };
struct Leg { Point knee, ankle; int toe; };
struct Pose {
    Leg far, near;
    int tail, front, lift;   // Mantle hem sweep, front-panel sweep, and shortening.
    Point staffTip;
};

// Contact, compression, passing, and extension, then the opposite foot leads.
// Knees and ankles are keyed separately so the swinging boot rolls off its toe
// and folds under the cloak instead of sliding on the same baseline.
inline constexpr Pose poses[] = {
    {{{24,43},{20,49},2}, {{38,44},{42,50},5}, -3,  1, 1, {43,52}},
    {{{23,44},{22,47},2}, {{36,45},{37,50},5}, -5,  0, 0, {44,51}},
    {{{31,42},{25,46},3}, {{33,44},{31,50},5}, -3, -1, 1, {46,50}},
    {{{37,43},{35,47},5}, {{30,44},{25,49},2}, -1, -2, 2, {48,50}},
    {{{39,44},{41,50},5}, {{28,43},{20,49},2}, -2, -1, 1, {50,51}},
    {{{36,45},{36,50},5}, {{26,42},{22,46},2}, -4,  0, 0, {51,52}},
    {{{31,44},{30,50},5}, {{34,41},{26,45},3}, -5,  1, 1, {49,51}},
    {{{27,44},{24,49},2}, {{41,42},{36,47},5}, -4,  2, 2, {46,50}},
    // Rising: drive the bright knee forward, tuck the dark heel, trail the cape.
    {{{22,40},{17,45},3}, {{43,39},{37,44},4}, -9,  0, 5, {51,47}},
    // Falling: open the stance, reach for ground, let the lining flare upward.
    {{{25,43},{22,49},3}, {{40,44},{43,50},5}, -7,  4, 5, {54,50}},
};

struct Canvas {
    std::uint8_t* rgba;

    std::uint8_t* at(int x, int y) const { return rgba + (y * width + x) * 4; }

    void cell(int x, int y, std::uint32_t rgb) const {
        if (x < 0 || x >= width / zoom || y < 0 || y >= height / zoom) return;
        for (int i = 0; i < zoom; ++i) {
            auto* p = at(x * zoom, y * zoom + i);
            for (int j = 0; j < zoom; ++j, p += 4) {
                p[0] = static_cast<std::uint8_t>(rgb >> 16);
                p[1] = static_cast<std::uint8_t>(rgb >> 8);
                p[2] = static_cast<std::uint8_t>(rgb);
                p[3] = 255;
            }
        }
    }

    // Rasterize onto the 1x art grid; even diagonal plates are pixel clusters.
    void shape(std::uint32_t rgb, std::initializer_list<Point> outline) const {
        const auto* end = outline.end();
        int left = width / zoom, right = 0, top = height / zoom, bottom = 0;
        for (const Point p : outline) {
            left = std::min(left, p.x);
            right = std::max(right, p.x);
            top = std::min(top, p.y);
            bottom = std::max(bottom, p.y);
        }
        for (int y = top; y < bottom; ++y) {
            for (int x = left; x < right; ++x) {
                bool inside = false;
                for (auto p = outline.begin(), prev = end - 1; p != end; prev = p, ++p) {
                    if ((p->y > y) == (prev->y > y)) continue;
                    const int dy = prev->y - p->y;
                    const int edge = (prev->x - p->x) * (2 * y + 1 - 2 * p->y);
                    const int center = dy * (2 * x + 1 - 2 * p->x);
                    if (dy > 0 ? center < edge : center > edge) inside = !inside;
                }
                if (inside) cell(x, y, rgb);
            }
        }
    }

    void over(int x, int y, const std::uint8_t* src) const {
        const unsigned a = src[3];
        if (!a) return;
        auto* dst = at(x, y);
        // All lower layers are transparent or opaque. Keep the export's soft
        // 3x outline where it meets air and blend it only over the solid plates.
        if (a == 255 || !dst[3]) {
            std::memcpy(dst, src, 4);
        } else {
            for (int i = 0; i < 3; ++i)
                dst[i] = static_cast<std::uint8_t>((src[i] * a + dst[i] * (255 - a) + 127) / 255);
        }
    }
};

inline void boot(Canvas c, Leg leg, bool near) {
    const Point hip = near ? Point{34,39} : Point{27,39};
    const Point k = leg.knee, a = leg.ankle;
    const int toe = leg.toe;
    // Slate rear boot, warmer and brighter near boot, using Veyr's original
    // leather, shin steel and gold toe glint rather than a new color ramp.
    c.shape(near ? 0x2c333e : 0x232a38, {
        {hip.x-3,hip.y-1}, {hip.x+3,hip.y-2}, {k.x+3,k.y-2},
        {k.x+3,k.y+1}, {a.x+2,a.y-1}, {a.x+toe,a.y}, {a.x+toe+1,a.y+2},
        {a.x-3,a.y+2}, {a.x-3,a.y-1}, {k.x-3,k.y+1}, {k.x-3,k.y-1},
    });
    c.shape(near ? 0x485960 : 0x303c4b, {
        {k.x-2,k.y-1}, {k.x+2,k.y-1}, {a.x+1,a.y-1}, {a.x-2,a.y-1},
    });
    if (near) {
        for (int x = a.x + 1; x <= a.x + toe - 1; ++x) c.cell(x, a.y, 0x81806a);
        c.cell(k.x + 1, k.y - 1, 0x7b7c6b);
    } else {
        c.cell(a.x + 1, a.y, 0x3d4550);
        c.cell(a.x + 2, a.y, 0x3d4550);
    }
}

// Integer interpolation rounded symmetrically around zero.
inline int scaleBy(int n, int value, int divisor) {
    const int product = n * value;
    return (product + (product < 0 ? -divisor / 2 : divisor / 2)) / divisor;
}

inline void staff(Canvas c, Point tip) {
    // Pivot below the original grip. Paint a continuous one-pixel grain so
    // the thin shaft doesn't break into dots when it crosses the pixel grid.
    constexpr int base = 47, elbow = 40;
    const int bend = base + (tip.x - base) / 2 - 1;
    for (int y = join; y < tip.y; ++y) {
        const int x = y < elbow ? base + scaleBy(y - join, bend - base, elbow - join)
                               : bend + scaleBy(y - elbow, tip.x - bend, tip.y - elbow - 1);
        c.cell(x - 1, y, 0x252d37);
        c.cell(x + 1, y, 0x252d37);
        if (y < join + 3) c.cell(x + 2, y, 0x252d37);
        c.cell(x, y, y == tip.y - 1 ? 0x252d37 : 0x867b69);
    }
}

} // namespace player_art_detail

inline void animatePlayerPose(std::uint8_t* rgba, int w, int h, int frame) {
    namespace art = player_art_detail;
    constexpr int frameCount = sizeof(art::poses) / sizeof(art::poses[0]);
    if (!rgba || w != art::width || h != art::height || frame < 0 || frame >= frameCount) return;
    const auto& pose = art::poses[frame];
    const art::Canvas c{rgba};
    constexpr int zoom = art::zoom, join = art::join, hem = art::hem, cloakW = art::cloakW;

    // Retain the exported oxblood split and side-panel shading, but wave and
    // foreshorten the cropped mantle over the new legs. Only the moving strip
    // needs a scratch copy; there is no heap allocation.
    constexpr int rowBytes = cloakW * zoom * 4;
    std::uint8_t cloak[(hem - join) * zoom][rowBytes];
    for (int y = 0; y < (hem - join) * zoom; ++y)
        std::memcpy(cloak[y], c.at(0, join * zoom + y), rowBytes);
    // The idle export also baked a ground shadow and a moss tuft into this area.
    std::memset(c.at(0, join * zoom), 0, (h - join * zoom) * w * 4);

    art::staff(c, pose.staffTip);
    art::boot(c, pose.far, false);
    art::boot(c, pose.near, true);

    const int rows = hem - join - pose.lift;
    constexpr int split = 29; // The lining marks the pivot between cloak panels.
    for (int y = 0; y < rows; ++y) {
        const int sy = art::scaleBy(y, hem - join - 1, rows - 1);
        const int tail = art::scaleBy(y * y, pose.tail, (rows - 1) * (rows - 1));
        const int front = art::scaleBy(y, pose.front, rows - 1);
        for (int x = std::max(0, tail); x < cloakW + front; ++x) {
            const int sx = x < split ? art::scaleBy(x - tail, split, split - tail)
                                     : split + art::scaleBy(x - split, cloakW - split, cloakW + front - split);
            if (sx < 0 || sx >= cloakW) continue;
            for (int dy = 0; dy < zoom; ++dy)
                for (int dx = 0; dx < zoom; ++dx)
                    c.over(x * zoom + dx, (join + y) * zoom + dy,
                           cloak[sy * zoom + dy] + (sx * zoom + dx) * 4);
        }
    }
}

} // namespace rainlight
