#include "rainlight.hpp"
#include "game.hpp"
#include "player_art.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <utility>

#include <cstdint>

namespace rainlight {
namespace {
constexpr double pi = 3.141592653589793;
constexpr std::size_t plate = width * height * 4;
constexpr std::size_t poseSize = spriteWidth * spriteHeight * 4;
struct Blade {int x, y, h, lean; unsigned color;};
#include "grass.inc"

struct Canvas {
    std::uint8_t* out;
    int stride;
    SceneBounds bounds{};
    int origin = 0;
    bool visible(double x, double radius) const {
        return (x + radius) * scale + origin >= bounds.left &&
               (x - radius) * scale + origin < bounds.right;
    }
    void pixel(int x, int y, unsigned rgb, int a = 255) const {
        auto* p = out + (std::size_t(y) * stride + x) * 4;
        if (a == 255) {
            p[0] = rgb >> 16; p[1] = rgb >> 8; p[2] = rgb;
        } else {
            for (int i = 0; i < 3; ++i) {
                const int v = (rgb >> (16 - 8*i)) & 255;
                p[i] = static_cast<std::uint8_t>((v*a + p[i]*(255-a) + 127)/255);
            }
        }
    }
    void box(double x, double y, double w, int h, unsigned color, int a = 255) const {
        if (a <= 0) return;
        const int xx = static_cast<int>(std::floor(x * scale)) + origin;
        const int yy = static_cast<int>(std::floor(y * scale));
        const int right = std::min(bounds.right, xx + static_cast<int>(std::round(w * scale)));
        const int left = std::max(bounds.left, xx);
        for (int j = std::max(bounds.top, yy); left < right && j < std::min(bounds.bottom, yy+h*scale); ++j)
            for (int i = left; i < right; ++i) pixel(i,j,color,a);
    }
    // Replay plan for a layer whose content never changes: the per-pixel
    // alpha classification is paid once, when the plan is built, instead of
    // on every frame. Entries are (offset, length) pairs: length > 0 is an
    // opaque span copied with one memcpy; length == 0 is one semi-transparent
    // pixel blended exactly as pixel() would. Offsets are layer-local.
    // Spans never cross source rows. Map each offset through the output stride.
    template<std::uint32_t layerWidth>
    void plan(const std::uint8_t* src, const std::vector<std::uint32_t>& entries,
              int x, int y, std::size_t first = 0, std::size_t last = std::size_t(-1)) const {
        x += origin;
        last = std::min(last, entries.size());
        // Sprites can extend off the scene near its edges. Never form a
        // pointer before the buffer, even if the visible span is inside it.
        const bool inside = x >= bounds.left && x <= bounds.right - int(layerWidth) && y >= bounds.top &&
            y <= bounds.bottom - (layerWidth == width ? height : spriteHeight);
        auto* origin = inside ? out + (std::size_t(y) * stride + x) * 4 : nullptr;
        for (std::size_t k = first; k < last; k += 2) {
            const std::uint32_t offset = entries[k];
            const std::uint32_t length = entries[k+1];
            const auto* from = src + std::size_t(offset)*4;
            const int row = int(offset/layerWidth);
            const int col = int(offset%layerWidth);
            std::uint8_t* to;
            std::uint32_t count = length;
            if (inside) {
                to = origin + (std::size_t(row)*stride + col)*4;
            } else {
                if (y + row < bounds.top || y + row >= bounds.bottom) continue;
                const int left = x + col;
                const int start = std::max(bounds.left, left);
                const int end = std::min(bounds.right, left + int(length ? length : 1));
                if (end <= start) continue;
                if (length) count = end - start;
                from += (start - left)*4;
                to = out + (std::size_t(y + row)*stride + start)*4;
            }
            if (count) {
                std::memcpy(to, from, std::size_t(count)*4);
            } else {
                const int a = from[3];
                for (int i = 0; i < 3; ++i) {
                    const int v = from[i];
                    to[i] = static_cast<std::uint8_t>((v*a + to[i]*(255-a) + 127)/255);
                }
            }
        }
    }
    void light(int cx, int cy, int radius, int intensity, const double* falloff) const {
        cx += origin;
        const int left = std::max(-radius,bounds.left-cx), right = std::min(radius,bounds.right-1-cx);
        if (left > right) return;
        for (int y=std::max(-radius,bounds.top-cy); y<=std::min(radius,bounds.bottom-1-cy); ++y)
        for (int x=left; x<=right; ++x) {
            const int d2 = x*x+y*y;
            if (d2 >= radius*radius) continue;
            const double f = falloff[d2];
            auto* p = out + (std::size_t(cy+y)*stride+cx+x)*4;
            constexpr int tint[] = {235,169,99};
            for (int i=0; i<3; ++i) p[i] += static_cast<std::uint8_t>((255-p[i])*tint[i]*intensity*f*f/(255*255));
        }
    }
};

// Falloff 1 - sqrt(d2)/radius for every possible d2 < radius*radius; the
// exact double expression is evaluated once and reused every frame.
std::vector<double> lightFalloff(int radius) {
    std::vector<double> falloff(std::size_t(radius)*radius);
    for (int d2 = 0; d2 < radius*radius; ++d2) falloff[std::size_t(d2)] = 1 - std::sqrt(d2)/radius;
    return falloff;
}

// Stable particle seeds: animation is a pure function of scene time.
struct Seeds {
    std::uint32_t value = 91819;
    double unit() { value = value*1664525u+1013904223u; return value/4294967296.0; }
    int range(int lo,int hi) { return lo + static_cast<int>(unit()*(hi-lo+1)); }
};
double fract(double x) { return x-std::floor(x); }
double wrap(double x, double size) { return size*fract(x/size); }
double wind(double t, int x) { return std::sin(t*1.65-x*.043); }

struct LightPosition { double x, y; };
void rain(const Canvas& c,double t,bool near,std::optional<LightPosition> light) {
    Seeds rng;
    for(int i=0; i<145; ++i) {
        const int x=rng.range(0,sceneWidth-1), y=rng.range(0,sceneHeight-1);
        const double pace=rng.unit();
        const int len=rng.range(3,9);
        if((pace>.78)!=near) continue;
        const double yy=wrap(y+t*(64+pace*86),sceneHeight), xx=wrap(x-t*(13+pace*31),sceneWidth);
        if(!near && xx<69 && yy<180) continue;
        const double lit=light ? std::max(0.0,1-std::hypot(xx-light->x,yy-light->y)/31) : 0;
        const double slant=.24+wind(t,static_cast<int>(xx))*.07;
        const unsigned tint=lit>.16?0xffce8b:near?0x9aabbc:0xa2b6c3;
        const int a=lit>.16?static_cast<int>(54+lit*122):near?110:65;
        for(int j=0;j<len;++j) c.box(xx-j*slant,yy+j,1,1,tint,a);
    }
}

void water(const Canvas& c,double t, bool ravine, double scroll = 0, const Game* game = nullptr) {
    Seeds rng;
    for(int i=0;i<62;++i) {
        const int x=rng.range(0,479), y=rng.range(209,268), len=rng.range(2,17);
        const double a=std::sin(t*1.65+rng.unit()*2*pi);
        if (a <= .24) continue;
        const double left = wrap(x - std::fmod(scroll, sceneWidth) + t*(5+(y-208)*.12), sceneWidth);
        if (!c.visible(left, len)) continue;
        const int opacity = static_cast<int>(20+a*48);
        if (!game) c.box(left,y,len,1,0xa0dccb,opacity);
        else for (int i = 0; i < len; ++i) {
            const double worldX = scroll + left + i;
            if ((worldX < starterWest || worldX >= starterEast) && y+1 <= game->groundAt(worldX))
                c.box(left+i,y,1,1,0xa0dccb,opacity);
        }
    }
    if (!ravine) return;
    for(int i=0;i<52;++i) {
        const double f=rng.unit();
        const int dx=rng.range(-4,5), len=rng.range(1,12);
        const double bright=rng.unit();
        const bool split=rng.unit()<.2;
        const double v=fract(f+t*(.67+bright*.21));
        const double y=(split?127:120)+v*(split?72:83);
        const double x=(split?386:368)-(split?7:10)*v+dx*(.35+v*.65);
        c.box(x,y,1,std::min(len,205-static_cast<int>(y)),bright<.38?0xd6f4de:bright<.7?0xbce4d4:0x477f85,155);
    }
    for(int i=0;i<45;++i) {
        const int dy=rng.range(-4,3), len=rng.range(1,6);
        const double side=rng.unit(), v=fract(rng.unit()+t*(.45+side*.3));
        c.box(360+(side-.45)*v*91,205+dy+v*(4+side*5),len+v*5,1,0xc9f2dd,static_cast<int>(125*std::sin(v*pi)));
    }
    for(int i=0;i<46;++i) {
        const int x=rng.range(208,478), y=rng.range(210,268);
        const double f=fract(t*1.2+rng.unit()), w=1+f*(4+(y-210)*.09);
        const int a=static_cast<int>((1-f)*110);
        c.box(x-w,y,1+f*2,1,0xa5d2d7,a); c.box(x+w,y,1+f*2,1,0xa5d2d7,a);
        if(f>.25) c.box(x-w*.52,y+1+f,1+w,1,0xa5d2d7,a);
    }
}

void atmosphere(const Canvas& c,double t) {
    Seeds rng;
    for(int i=0;i<13;++i) {
        const int x=rng.range(62,159),y=rng.range(53,99);
        const double p=rng.unit(),v=fract(t*.105+p);
        const int w=rng.range(1,2);
        if(v>.08&&v<.96) c.box(x+v*89+std::sin(v*12+p)*7,y+v*118,w,1,v>.53?0xcbad75:0x7f946e,150);
    }
    constexpr std::array<std::array<double,3>,5> drips{{{96,87,.25},{116,72,.63},{135,55,.48},{190,58,.92},{243,36,.12}}};
    for(const auto& p:drips) {
        const double f=fract(t*.7+p[2]);
        const double d=f<.32?0:(f-.32)*(f-.32)*105;
        c.box(p[0]-d*.1,p[1]+d,1,1+int(d*.075),0xb9d1d5,155);
    }
}

// Cut stone, beveled metal and amber glass keep the route legible against the
// cool background. Only the lit lamps throw light into the rain.
void beacon(const Canvas& c, double x, double y, bool lit, double t, const double* falloff) {
    if (!c.visible(x, lit ? 23 : 6)) return;
    const double flameY = y-20;
    if (lit) c.light(int(x*scale), int(flameY*scale), 23*scale,
                     int(104 + 15*std::sin(t*5+x*.73)), falloff);
    c.box(x-6,y-2,12,3,0x263036);
    c.box(x-4,y-4,8,2,0x56615b);
    c.box(x-2,y-14,4,10,0x313b40);
    c.box(x-1,y-14,1,10,0x6b6a59);
    c.box(x-5,y-24,10,10,0x1a2129);
    c.box(x-4,y-24,8,2,0x828071);
    c.box(x-3,y-26,6,2,0x445055);
    c.box(x-3,y-22,6,6,lit ? 0xa65139 : 0x58767c);
    c.box(x-2,y-21,4,5,lit ? 0xf8b35d : 0x303d49);
    c.box(x-1,y-20,2,3,lit ? 0xffedae : 0x86b8bc);
    c.box(x-5,y-16,10,2,0x4e5553);
    for (int i=0; lit && i<4; ++i) {
        const double age = fract(t*.62+i*.259+x*.12);
        c.box(x + std::sin(t*2+i*3)*age*7, flameY-3-age*18, .67, 1,
              0xffca76, int((1-age)*160));
    }
}

void footsteps(const Canvas& c, const PlayerState& p, double t) {
    const auto burst = [&](double age, int count, double strength) {
        if (age < 0 || age > .33) return;
        const double x = p.x - p.vx*age;
        for (int i=0; i<count; ++i) {
            const double sign = i%2 ? 1 : -1;
            const double dx = age*sign*(13+i*3)*strength;
            const double y = p.y-3-age*(40+i*9)*strength+age*age*185;
            c.box(x+dx,y,.67,1,p.y>216 ? 0xb5e1dd : 0x98a88e,int((1-age/.33)*170));
        }
    };
    burst(t-p.lastStep, 4, .7);
    burst(t-p.lastLand, 8, 1);
}
}

bool CoverViewport::resize(int viewportWidth, int viewportHeight, double magnification,
                           double centerX, double centerY, double verticalAnchor) {
    if (viewportWidth < 1 || viewportHeight < 1 || viewportWidth > 4096 || viewportHeight > 4096 ||
        !std::isfinite(magnification) || !std::isfinite(centerX) || !std::isfinite(centerY) ||
        magnification < 1 || magnification > 4 || centerX < 0 || centerX > 1 || centerY < 0 || centerY > 1 ||
        !(verticalAnchor >= 0 && verticalAnchor <= 1)) return false;
    const double zoom = std::max(double(viewportWidth)/width, double(viewportHeight)/height)*magnification;
    const auto map = [zoom, magnification](int length, int sourceLength, double anchor, double center) {
        std::vector<int> indices(length);
        const double visible = length/zoom;
        const double maxStart = std::max(0.0, sourceLength-visible);
        const double crop = magnification == 1
            ? maxStart*anchor
            : std::clamp(center*sourceLength-visible*.5, 0.0, maxStart);
        for (int i=0; i<length; ++i) {
            indices[i] = std::clamp(static_cast<int>(std::floor((i+.5)/zoom+crop)), 0, sourceLength-1);
        }
        return indices;
    };
    // On wider displays preserve the same shoreline-biased framing as the Flutter cover layout.
    const auto columns = map(viewportWidth, width, .5, centerX);
    auto rows = map(viewportHeight, height, verticalAnchor, centerY);
    std::vector<ColumnRun> runs;
    runs.reserve(viewportWidth);
    bool contiguous = true;
    for (int col : columns) {
        if (!runs.empty() && runs.back().source == col) {
            ++runs.back().count;
            contiguous = false;
        } else {
            if (!runs.empty() && runs.back().source + 1 != col) contiguous = false;
            runs.push_back({col, 1});
        }
    }
    runs_.swap(runs);
    rows_.swap(rows);
    outputWidth_ = viewportWidth;
    contiguous_ = contiguous;
    inspection_ = magnification > 1;
    return true;
}

SceneBounds CoverViewport::sourceBounds() const {
    if (runs_.empty()) return {};
    return {runs_.front().source, rows_.front(), runs_.back().source + 1, rows_.back() + 1, inspection_};
}

bool CoverViewport::blit(const std::uint8_t* source, int sourceStride,
                         std::uint8_t* output, int outputStride) const {
    if (!source || !output || sourceStride < width || outputStride < outputWidth_ || runs_.empty()) return false;
    const auto outBytes = std::size_t(outputStride)*4;
    const auto rowBytes = std::size_t(outputWidth_)*4;
    int previous = -1;
    for (int y : rows_) {
        if (previous == y) {
            std::memcpy(output, output-outBytes, rowBytes);
        } else {
            const auto* row = source+std::size_t(y)*sourceStride*4;
            if (contiguous_) {
                std::memcpy(output, row+runs_.front().source*4, rowBytes);
            } else {
                // Repeated columns share a source pixel. Copy pairs at once;
                // memcpy preserves both the pixel bytes and unaligned access.
                auto* to = output;
                for (auto run : runs_) {
                    std::uint32_t pixel;
                    std::memcpy(&pixel, row+run.source*4, 4);
                    if (run.count == 1) {
                        std::memcpy(to, &pixel, 4);
                        to += 4;
                    } else {
                        const std::uint64_t pair = pixel | (std::uint64_t(pixel) << 32);
                        std::memcpy(to, &pair, 8);
                        to += 8;
                        if (run.count > 2) {
                            for (int pairs=run.count/2-1; pairs>0; --pairs, to+=8) std::memcpy(to, &pair, 8);
                            if (run.count%2) {
                                std::memcpy(to, &pixel, 4);
                                to += 4;
                            }
                        }
                    }
                }
            }
        }
        previous = y;
        output += outBytes;
    }
    return true;
}

Scene::Scene(std::vector<std::uint8_t> art, const CharacterAtlas* character) : art_(std::move(art)) {
    if (art_.size() != assetSize) return; // render() will reject it
    platePlan_ = buildLayerPlan(art_.data()+plate, width, height);
    std::size_t entry = 0;
    for (int y = 0; y <= height; ++y) {
        while (entry < platePlan_.size() && platePlan_[entry] < std::uint32_t(y * width)) entry += 2;
        plateRows_[y] = entry;
    }
    for (int y = 0; y < height; ++y) for (int side = 0; side < 2; ++side) {
        const int x = (side == 0 ? starterWest : starterEast) * scale;
        const auto* bg = art_.data() + (y * width + x) * 4;
        const auto* fg = bg + plate;
        const int a = fg[3];
        for (int i = 0; i < 3; ++i)
            starterEdges_[side][y*4+i] = (bg[i]*(255-a) + fg[i]*a + 127)/255;
    }
    lanternFalloff_ = lightFalloff(23*scale);
    if (character && character->idle.pixels.size() == poseSize) {
        animatedIdle_ = false;
        storeFrame(0, character->idle.pixels.data(), character->idle.light);
        for (std::size_t i = 0; i < motionPoseCount; ++i) {
            const auto& frame = character->poses[i];
            if (frame.pixels.size() == poseSize)
                storeFrame(idleFrameCount+i, frame.pixels.data(), frame.light);
        }
        return;
    }
    const auto* idle = art_.data() + 2*plate;
    for (std::size_t i = 0; i < idleFrameCount; ++i)
        storeFrame(i, idle+poseSize*i, SpriteAnchor{57,23});
    std::vector<std::uint8_t> scratch(poseSize);
    for (std::size_t i = 0; i < motionPoseCount; ++i) {
        std::fill(scratch.begin(), scratch.end(), 0);
        const auto light = paintVeyrPose(scratch.data(), idle+poseSize*2, static_cast<MotionPose>(i));
        storeFrame(idleFrameCount+i, scratch.data(), light);
    }
}

void Scene::storeFrame(std::size_t frame, const std::uint8_t* pixels, std::optional<SpriteAnchor> light) {
    if (light && (light->x < 0 || light->x >= spriteWidth/scale ||
                  light->y < 0 || light->y >= spriteHeight/scale)) light.reset();
    auto& normal = playerArt_[0][frame];
    normal.pixels.assign(pixels, pixels+poseSize);
    normal.plan = buildLayerPlan(pixels, spriteWidth, spriteHeight);
    normal.light = light;
    auto& mirror = playerArt_[1][frame];
    mirror.pixels.resize(poseSize);
    for (int y = 0; y < spriteHeight; ++y) for (int x = 0; x < spriteWidth; ++x)
        std::memcpy(mirror.pixels.data() + (y*spriteWidth + x)*4,
                    pixels + (y*spriteWidth + spriteWidth-1-x)*4, 4);
    mirror.plan = buildLayerPlan(mirror.pixels.data(), spriteWidth, spriteHeight);
    if (light) mirror.light = SpriteAnchor{spriteWidth/scale-light->x, light->y};
}

std::vector<std::uint32_t> Scene::buildLayerPlan(const std::uint8_t* src,
                                                 std::uint32_t w, std::uint32_t h) const {
    std::vector<std::uint32_t> entries;
    for (std::uint32_t row = 0; row < h; ++row) {
        const std::uint32_t end = (row+1)*w;
        for (std::uint32_t offset = row*w; offset < end;) {
            const int a = src[std::size_t(offset)*4+3];
            if (a == 0) { ++offset; continue; }
            auto last = offset + 1;
            if (a == 255) {
                while (last < end && src[std::size_t(last)*4+3] == 255) ++last;
            }
            entries.push_back(offset);
            entries.push_back(a == 255 ? last-offset : 0);
            offset = last;
        }
    }
    return entries;
}

const Scene::TerrainStrip& Scene::terrainStrip(const Game& game, std::int64_t chunk, int start, int end) const {
    constexpr int chunkPixels = worldChunk * scale;
    const auto base = chunk * chunkPixels;
    const bool west = base + start < starterWest * scale;
    const int seam = (west ? starterWest : starterEast) * scale;
    const double edgeHeight = game.starterEdgeHeight(west);
    const auto slots = std::int64_t(terrainCache_.size());
    auto& strip = terrainCache_[(chunk % slots + slots) % slots];
    if (strip.chunk == chunk && strip.start == start && strip.end == end && strip.edgeHeight == edgeHeight)
        return strip;
    strip.chunk = chunk;
    strip.start = start;
    strip.end = end;
    strip.edgeHeight = edgeHeight;
    const int w = end - start;
    strip.pixels.resize(std::size_t(w) * height * 4);
    struct Column { int bed, ridge, trees, reed, alpha; std::uint32_t seed; };
    std::array<Column, chunkPixels> columns;
    for (int i = 0; i < w; ++i) {
        const auto x = base + start + i;
        const double worldX = double(x) / scale;
        const double phase = std::fmod(worldX, 8192.0) * (2 * pi / 8192);
        std::uint32_t seed = std::uint32_t(x) * 747796405u + 2891336453u;
        seed = ((seed >> ((seed >> 28) + 4)) ^ seed) * 277803737u;
        const int bed = int(std::ceil(game.groundAt(worldX) * scale));
        const int ridge = int((120 + 19*std::sin(17*phase) + 13*std::sin(31*phase)) * scale);
        const int trees = ridge + 108 - int(31*std::abs(std::sin(137*phase)*std::sin(211*phase)));
        const auto distance = std::min<std::int64_t>(48*scale, std::abs(x - seam));
        columns[i] = {bed, ridge, trees, bed < 219*scale && (seed & 31) == 0 ? 3+int(seed>>28) : 0,
                      int(distance*256/(48*scale)), seed};
    }
    const auto& edge = starterEdges_[west ? 0 : 1];
    for (int y = 0; y < height; ++y) {
        auto* out = strip.pixels.data() + std::size_t(y) * w * 4;
        for (int i = 0; i < w; ++i, out += 4) {
            const auto& col = columns[i];
            unsigned rgb;
            if (y >= col.bed) rgb = y < col.bed + 4 ? 0x53665c : y < col.bed + 15 ? 0x384a49 : 0x27353c;
            else if (y >= col.bed - col.reed) rgb = 0x687b65;
            else if (y >= waterline * scale) rgb = y < waterline*scale + 3 ? 0x709393 : 0x365968;
            else if (y >= col.trees) rgb = 0x415c64;
            else if (y >= col.ridge) rgb = 0x4e6476;
            else rgb = y < 40 * scale ? 0x252e49 : y < 85 * scale ? 0x38445b : 0x505a70;
            const unsigned grain = ((col.seed >> ((y / 2) & 15)) ^ (unsigned(y/2)*397u)) & 3;
            for (int k = 0; k < 3; ++k) {
                const unsigned tint = ((rgb >> (16 - 8*k)) & 255) + grain;
                out[k] = (tint*col.alpha + edge[y*4+k]*(256-col.alpha)) >> 8;
            }
            out[3] = 255;
        }
    }
    return strip;
}

void Scene::drawTerrain(std::uint8_t* output, int stride, const Game& game,
                        std::int64_t camera, SceneBounds bounds) const {
    constexpr int chunkPixels = worldChunk * scale;
    constexpr int west = starterWest * scale, east = starterEast * scale;
    const auto end = camera + bounds.right;
    for (auto x = camera + bounds.left; x < end;) {
        const std::uint8_t* src;
        int srcStride, count;
        if (x >= west && x < east) {
            src = art_.data() + x * 4;
            srcStride = width;
            count = int(std::min<std::int64_t>(end, east) - x);
        } else {
            const auto chunk = chunkAtPixel(x);
            const auto base = chunk * chunkPixels;
            const int start = x < west ? 0 : int(std::max<std::int64_t>(0, east - base));
            const int stop = x < west ? int(std::min<std::int64_t>(chunkPixels, west - base)) : chunkPixels;
            const auto& strip = terrainStrip(game, chunk, start, stop);
            srcStride = stop - start;
            src = strip.pixels.data() + (x - base - start) * 4;
            count = int(std::min(end, base + stop) - x);
        }
        auto* dst = output + (std::size_t(bounds.top)*stride + (x-camera))*4;
        src += std::size_t(bounds.top) * srcStride * 4;
        for (int y = bounds.top; y < bounds.bottom; ++y) {
            std::memcpy(dst, src, count*4);
            if (y + 1 < bounds.bottom) { dst += stride*4; src += srcStride*4; }
        }
        x += count;
    }
}

bool Scene::render(std::uint8_t* output,int stride,double seconds) const {
    return compose(output, stride, seconds, nullptr, false, {});
}

bool Scene::renderGame(std::uint8_t* output, int stride, double seconds,
                       const Game& game, bool reducedMotion, SceneBounds bounds) const {
    return compose(output, stride, seconds, &game, reducedMotion, bounds);
}

bool Scene::compose(std::uint8_t* output, int stride, double seconds,
                    const Game* game, bool reducedMotion, SceneBounds bounds) const {
    if (!output || stride < width || art_.size() != assetSize || !std::isfinite(seconds) ||
        bounds.left < 0 || bounds.right > width || bounds.left >= bounds.right ||
        bounds.top < 0 || bounds.bottom > height || bounds.top >= bounds.bottom) return false;
    const double t=reducedMotion ? 0.0 : std::clamp(seconds,0.0,1e9);
    const Canvas c{output,stride,bounds};
    const auto camera = game ? game->cameraPixel(bounds) : 0;
    const double scroll = double(camera) / scale;
    if (game) drawTerrain(output, stride, *game, camera, bounds);
    else for (int y=0; y<height; ++y)
        std::memcpy(output+std::size_t(y)*stride*4,art_.data()+std::size_t(y)*width*4,width*4);
    PlayerState local;
    if (game) {
        local = game->player();
        local.x -= scroll;
    }
    const bool mirrored = game && local.facing < 0;
    const double px = game ? local.x-33 : 116;
    const double py = game ? local.y-59 : 157;
    const auto& frames = playerArt_[mirrored ? 1 : 0];
    const int idle = animatedIdle_ ? std::clamp(2+static_cast<int>(std::round(wind(t,148)*2)),0,4) : 0;
    std::size_t frame = idle;
    if (game && local.pose != MotionPose::idle) {
        const auto key = idleFrameCount + static_cast<std::size_t>(local.pose);
        if (!frames[key].pixels.empty()) frame = key;
    }
    const auto& sprite = frames[frame];
    const int x = int(std::round(px*scale)), y = int(std::round(py*scale));
    std::optional<LightPosition> light;
    if (sprite.light) light = LightPosition{double(x)/scale+sprite.light->x,
                                            double(y)/scale+sprite.light->y};
    const double intensity=.78+.15*std::sin(t*5.7)+.07*std::sin(t*11.2);
    const auto authoredLeft = std::max<std::int64_t>(bounds.left, starterWest*scale-camera);
    const auto authoredRight = std::min<std::int64_t>(bounds.right, starterEast*scale-camera);
    const bool showArt = !game || authoredLeft < authoredRight;
    Canvas art = c;
    if (game && showArt) {
        art.origin = -int(camera); // Camera is close to the authored region here.
        art.bounds.left = int(authoredLeft);
        art.bounds.right = int(authoredRight);
    }
    if (showArt) water(art,t,true);
    if (game && (!showArt || authoredRight-authoredLeft < bounds.right-bounds.left))
        water(c,t,false,scroll,game);
    if (!reducedMotion) rain(c,t,false,light);
    if (showArt) {
        art.plan<width>(art_.data()+plate, platePlan_, 0, 0, plateRows_[bounds.top], plateRows_[bounds.bottom]);
        // The puddle flicker and grass belong to the authored foreground only.
        if (art.visible(175, 14)) for(int j=0;j<5;++j)
            art.box(170+j*.7+std::sin(t*4.6+j*1.7)*(1+j*.55),215+j,5+j,1,0xffbc6e,static_cast<int>(intensity*(.84-j*.105)*165));
        for (const auto& b : grass) if (art.visible(b.x, b.h + std::abs(b.lean))) {
            const double d=b.lean+wind(t,b.x)*b.h*.3;
            for(int j=0;j<b.h;++j) { const double f=double(j)/b.h; art.box(b.x+f*f*d,b.y-j,1,1,b.color); }
        }
    }
    if (game) {
        if (showArt) for (const auto& b : game->beacons()) beacon(c,b.x-scroll,b.y,b.lit,t,lanternFalloff_.data());
        const auto first = chunkAtPixel(camera + bounds.left - 23*scale);
        const auto last = chunkAtPixel(camera + bounds.right + 23*scale);
        for (auto i = first; i <= last; ++i) {
            if (const auto b = Game::waymark(i))
                beacon(c,b->x-scroll,b->y,game->waymarkLit(i),t,lanternFalloff_.data());
        }
        if (!reducedMotion) footsteps(c,local,seconds);
        if (frame >= idleFrameCount || !animatedIdle_) {
            const double lift = std::clamp(game->aboveGround()/34, 0.0, 1.0);
            const double foot = game->surfaceY()+1;
            const int opacity = int(104-72*lift);
            c.box(local.x-10-lift*3, foot, 20+lift*6, 1, 0x101922, opacity/2);
            c.box(local.x-7-lift*2, foot+1, 14+lift*4, 1, 0x101922, opacity);
        }
    }
    if (c.visible(px + 33, 33)) c.plan<spriteWidth>(sprite.pixels.data(),sprite.plan,x,y);
    if (light)
        c.light(x+sprite.light->x*scale,y+sprite.light->y*scale,23*scale,
                static_cast<int>(175*intensity),lanternFalloff_.data());
    if (!reducedMotion) {
        if (showArt) atmosphere(art,t);
        rain(c,t,true,light);
    }
    return true;
}
}
