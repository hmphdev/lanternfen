#pragma once

#include "rainlight.hpp"

#include <algorithm>
#include <cstdint>
#include <cstring>
#include <initializer_list>

namespace rainlight {
namespace player_art_detail {

// Veyr's 66x59 source crop at 3x. Pose offsets are whole art pixels.
constexpr int zoom = scale;
constexpr int width = spriteWidth;
constexpr int height = spriteHeight;
constexpr int join = 33;
constexpr int hem = 49;
constexpr int cloakW = 44;

struct Point { int x, y; };
struct Leg { Point knee, ankle; int toe; };
struct Pose {
    Leg far, near;
    Point shoulders, hips, hand, lantern;
    int tail, front, lift;  // Absolute hem sweep and shortening, independent of torso.
    Point staffTip;
};

// The support ankle backs up four art pixels per distance key on level ground.
// The high and low poses change the upper silhouette without moving its sole.
// One shared gait, but these poses (and their equipment follow-through) are Veyr's.
inline constexpr Pose poses[] = {
    //                                  shoulders hips   hand   lantern  hem        staff
    {{{26,44},{23,50},3}, {{35,45},{39,50},4}, {1,0}, {0,0}, {1,0}, {-1,0}, -1, 1, 0, {49,51}}, // contact
    {{{27,45},{25,49},3}, {{36,46},{35,50},4}, {3,3}, {1,2}, {2,1}, { 0,1},  1, 1, 0, {48,51}}, // load
    {{{29,43},{32,46},3}, {{33,45},{31,50},4}, {1,1}, {0,0}, {0,1}, { 1,1}, -1, 1, 1, {47,51}}, // pass
    {{{34,43},{37,47},3}, {{29,44},{27,50},4}, {2,-1},{1,-1},{0,-1},{ 1,0}, -4, 0, 2, {47,51}}, // push
    {{{34,45},{38,50},3}, {{30,45},{23,50},4}, {0,0}, {0,0}, {-1,0},{ 0,0}, -2, 0, 0, {47,51}},
    {{{34,46},{34,50},3}, {{30,45},{25,49},4}, {2,3}, {0,2}, {-1,1},{-1,1},  0, 1, 0, {48,51}},
    {{{32,45},{30,50},3}, {{34,43},{32,46},4}, {0,1}, {0,0}, {0,1}, {-2,1}, -1, 1, 1, {49,51}},
    {{{28,44},{26,50},3}, {{37,43},{38,47},4}, {2,-1},{1,-1},{1,-1},{-1,0}, -4, 0, 2, {49,51}},
    // A committed first step, then either leg can catch a stop.
    {{{26,45},{24,50},3}, {{36,44},{35,48},4}, {4,2}, {1,1}, {2,0}, {-1,1}, -3, 1, 0, {47,51}},
    {{{29,45},{27,49},3}, {{37,46},{39,50},4}, {-2,2},{0,1}, {1,1}, { 2,1},  2, 2, 0, {48,51}},
    {{{35,46},{38,50},3}, {{30,45},{28,49},4}, {-2,2},{0,1}, {1,1}, { 2,1},  2, 2, 0, {48,51}},
    // Extension off the bank, tuck, reach toward the floor, catch, and rise.
    {{{25,44},{22,51},3}, {{37,42},{36,45},4}, {4,-2},{1,-1},{2,-2},{ 0,-1},-4, 0, 3, {46,51}},
    {{{29,42},{25,46},3}, {{39,41},{34,45},4}, {3,1}, {1,0}, {1,-2},{-1,-2},-5, 1, 4, {45,49}},
    {{{27,45},{25,50},3}, {{37,45},{38,49},4}, {-1,-1},{0,0},{2,0}, { 2,0}, -3, 2, 2, {50,51}},
    {{{28,45},{26,50},3}, {{36,46},{37,50},4}, {2,3}, {1,2}, {1,2}, { 2,2},  1, 2, 0, {48,51}},
    {{{28,47},{25,50},3}, {{40,47},{39,50},4}, {5,5}, {2,3}, {0,3}, { 3,3},  3, 3, 0, {49,51}},
    {{{28,44},{27,50},3}, {{34,45},{35,50},4}, {1,1}, {0,1}, {-1,1},{-1,2}, -1, 0, 0, {48,51}},
};
static_assert(sizeof(poses) / sizeof(poses[0]) == motionPoseCount);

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

inline void boot(Canvas c, Leg leg, bool near, Point hips) {
    const Point hip{(near ? 34 : 27) + hips.x, 39 + hips.y};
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

// Copy one art pixel with its original 3x antialiased outline intact.
inline void stamp(Canvas dst, const std::uint8_t* source, int x, int y, int sx, int sy) {
    if (x < 0 || y < 0 || x >= width / zoom || y >= height / zoom) return;
    for (int dy = 0; dy < zoom; ++dy)
        for (int dx = 0; dx < zoom; ++dx)
            dst.over(x * zoom + dx, y * zoom + dy,
                     source + ((sy * zoom + dy) * width + sx * zoom + dx) * 4);
}

inline void equipment(Canvas c, const std::uint8_t* source, const Pose& p) {
    const Point hand{48+p.hand.x, 25+p.hand.y};
    const Point tip = p.staffTip;
    const Point hook{58+p.hand.x, 11+p.hand.y};
    c.shape(0x252d37, {{hand.x-2,hand.y}, {hand.x+2,hand.y}, {tip.x+2,tip.y}, {tip.x-1,tip.y}});
    c.shape(0x867b69, {{hand.x,hand.y}, {hand.x+1,hand.y}, {tip.x+1,tip.y-1}, {tip.x,tip.y-1}});
    // The grip drives the staff; the lantern is a separate, lagging attachment.
    for (int y = 0; y < 25; ++y)
        for (int x = 46; x < (y < 14 ? 61 : 51); ++x)
            stamp(c, source, x+p.hand.x, y+p.hand.y, x, y);
    const Point hanger{57+p.lantern.x, 19+p.lantern.y};
    for (int y = hook.y; y < hanger.y; ++y) {
        const int x = hook.x + scaleBy(y-hook.y, hanger.x-hook.x, hanger.y-hook.y);
        c.cell(x, y, 0x84765d);
    }
    for (int y = 18; y < 30; ++y)
        for (int x = 52; x < width / zoom; ++x)
            stamp(c, source, x+p.lantern.x, y+p.lantern.y, x, y);

    const Point shoulder{39+p.shoulders.x, 22+p.shoulders.y};
    const Point elbow{(shoulder.x+hand.x)/2, std::max(shoulder.y+3, hand.y+4)};
    c.shape(0x3e4a53, {{shoulder.x-2,shoulder.y-2}, {shoulder.x+2,shoulder.y-1},
        {elbow.x,elbow.y-2}, {hand.x-1,hand.y-1}, {hand.x+1,hand.y+2},
        {elbow.x+1,elbow.y+2}, {elbow.x-2,elbow.y+1}, {shoulder.x-2,shoulder.y+3}});
    c.shape(0x65716e, {{shoulder.x,shoulder.y}, {shoulder.x+1,shoulder.y},
        {elbow.x,elbow.y-1}, {hand.x-1,hand.y}, {hand.x,hand.y+1},
        {elbow.x,elbow.y+1}});
    c.shape(0xb19a79, {{hand.x-1,hand.y-1}, {hand.x+2,hand.y-1},
                       {hand.x+2,hand.y+2}, {hand.x-1,hand.y+2}});
    c.cell(hand.x+1, hand.y, 0xd1b890);
}

} // namespace player_art_detail

// Bake from Veyr's original art only once. Characters with authored frames
// supply their own atlas instead; the controller does not call this code.
inline SpriteAnchor paintVeyrPose(std::uint8_t* rgba, const std::uint8_t* base, MotionPose frame) {
    using namespace player_art_detail;
    const auto& pose = poses[static_cast<std::size_t>(frame)];
    const Canvas c{rgba};
    boot(c, pose.far, false, pose.hips);
    boot(c, pose.near, true, pose.hips);

    // Preserve the hand-drawn mask and shoulders, leaning them over the hips.
    // Inverse-map target rows so stretching never leaves a transparent seam.
    constexpr int shoulderRow = 22;
    const int bottom = join + pose.hips.y;
    const int shoulder = shoulderRow + pose.shoulders.y;
    for (int y = std::max(0, pose.shoulders.y); y < bottom; ++y) {
        const int sy = y < shoulder ? y - pose.shoulders.y
            : shoulderRow + (y - shoulder) * (join - shoulderRow) / (bottom - shoulder);
        const int dx = pose.shoulders.x + (y < shoulder ? 0 :
            scaleBy(y - shoulder, pose.hips.x - pose.shoulders.x, bottom - shoulder));
        // The arm and staff cross the body near the grip and are redrawn as a continuous shape.
        const int right = sy < 20 ? 46 : sy == 20 ? 38 : 40;
        for (int x = 0; x < right; ++x) stamp(c, base, x+dx, y, x, sy);
    }

    const int rows = hem - pose.lift - bottom;
    constexpr int split = 29;
    for (int y = 0; y < rows; ++y) {
        const int sy = join + scaleBy(y, hem - join - 1, rows - 1);
        const int tail = pose.hips.x + scaleBy(y*y, pose.tail - pose.hips.x, (rows-1)*(rows-1));
        const int front = pose.hips.x + scaleBy(y, pose.front - pose.hips.x, rows-1);
        const int panel = split + (tail + front) / 2;
        for (int x = tail; x < cloakW + front; ++x) {
            const int sx = x < panel ? (x-tail)*split/(panel-tail)
                : split + (x-panel)*(cloakW-split)/(cloakW+front-panel);
            stamp(c, base, x, bottom+y, sx, sy);
        }
    }
    equipment(c, base, pose);
    return {57+pose.lantern.x, 23+pose.lantern.y};
}

} // namespace rainlight
