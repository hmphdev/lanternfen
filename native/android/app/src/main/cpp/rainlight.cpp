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
    void pixel(int x, int y, unsigned rgb, int a = 255) const {
        if (x < 0 || x >= width || y < 0 || y >= height || a <= 0) return;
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
        const int xx = static_cast<int>(std::floor(x * scale)), yy = static_cast<int>(std::floor(y * scale));
        const int ww = static_cast<int>(std::round(w * scale));
        for (int j=0; j<h*scale; ++j) for (int i=0; i<ww; ++i) pixel(xx+i,yy+j,color,a);
    }
    // Replay plan for a layer whose content never changes: the per-pixel
    // alpha classification is paid once, when the plan is built, instead of
    // on every frame. Entries are (offset, length) pairs: length > 0 is an
    // opaque span copied with one memcpy; length == 0 is one semi-transparent
    // pixel blended exactly as pixel() would. Offsets are layer-local.
    // Spans never cross source rows. Map each offset through the output stride.
    template<std::uint32_t layerWidth>
    void plan(const std::uint8_t* src, const std::vector<std::uint32_t>& entries,
              int x, int y, int squash = 0) const {
        // Sprites can extend off the scene near its edges. Never form a
        // pointer before the buffer, even if the visible span is inside it.
        const bool inside = x >= 0 && x <= width - int(layerWidth) && y >= 0 &&
            y <= (layerWidth == width ? 0 : height - spriteHeight + squash);
        auto* origin = inside ? out + (std::size_t(y) * stride + x) * 4 : nullptr;
        for (std::size_t k = 0; k < entries.size(); k += 2) {
            const std::uint32_t offset = entries[k];
            const std::uint32_t length = entries[k+1];
            const auto* from = src + std::size_t(offset)*4;
            int row = int(offset/layerWidth);
            const int col = int(offset%layerWidth);
            if (squash != 0) {
                // Drop scanlines rather than blending them; the bottom of the
                // sprite stays planted while its torso settles into the step.
                const int skipped = row * squash / spriteHeight;
                if ((row + 1) * squash / spriteHeight != skipped) continue;
                row -= skipped;
            }
            std::uint8_t* to;
            std::uint32_t count = length;
            if (inside) {
                to = origin + (std::size_t(row)*stride + col)*4;
            } else {
                if (y + row < 0 || y + row >= height) continue;
                const int left = x + col;
                const int start = std::max(0, left);
                const int end = std::min(width, left + int(length ? length : 1));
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
        for (int y=std::max(-radius,-cy); y<=std::min(radius,height-1-cy); ++y)
        for (int x=std::max(-radius,-cx); x<=std::min(radius,width-1-cx); ++x) {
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

void rain(const Canvas& c,double t,bool near,double lightX=173,double lightY=180) {
    Seeds rng;
    for(int i=0; i<145; ++i) {
        const int x=rng.range(0,sceneWidth-1), y=rng.range(0,sceneHeight-1);
        const double pace=rng.unit();
        const int len=rng.range(3,9);
        if((pace>.78)!=near) continue;
        const double yy=wrap(y+t*(64+pace*86),sceneHeight), xx=wrap(x-t*(13+pace*31),sceneWidth);
        if(!near && xx<69 && yy<180) continue;
        const double lit=std::max(0.0,1-std::hypot(xx-lightX,yy-lightY)/31);
        const double slant=.24+wind(t,static_cast<int>(xx))*.07;
        const unsigned tint=lit>.16?0xffce8b:near?0x9aabbc:0xa2b6c3;
        const int a=lit>.16?static_cast<int>(54+lit*122):near?110:65;
        for(int j=0;j<len;++j) c.box(xx-j*slant,yy+j,1,1,tint,a);
    }
}

void water(const Canvas& c,double t) {
    Seeds rng;
    for(int i=0;i<62;++i) {
        const int x=rng.range(0,479), y=rng.range(209,268), len=rng.range(2,17);
        const double a=std::sin(t*1.65+rng.unit()*2*pi);
        if(a>.24) c.box(wrap(x+t*(5+(y-208)*.12),sceneWidth),y,len,1,0xa0dccb,static_cast<int>(20+a*48));
    }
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
    return true;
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

Scene::Scene(std::vector<std::uint8_t> art) : art_(std::move(art)) {
    if (art_.size() != assetSize) return; // render() will reject it
    platePlan_ = buildLayerPlan(art_.data()+plate, width, height);
    for (int pose = 0; pose < 5; ++pose)
        spritePlans_[pose] = buildLayerPlan(art_.data()+2*plate+poseSize*pose, spriteWidth, spriteHeight);
    for (int i = 0; i < int(playerArt_[0].size()); ++i) {
        auto& normal = playerArt_[0][i];
        auto& mirror = playerArt_[1][i];
        const auto* base = art_.data() + 2*plate + poseSize*(i < 5 ? i : 2);
        if (i >= 5) {
            normal.pixels.assign(base, base + poseSize);
            animatePlayerPose(normal.pixels.data(), spriteWidth, spriteHeight, i-5);
            normal.plan = buildLayerPlan(normal.pixels.data(), spriteWidth, spriteHeight);
            base = normal.pixels.data();
        }
        mirror.pixels.resize(poseSize);
        for (int y = 0; y < spriteHeight; ++y) for (int x = 0; x < spriteWidth; ++x)
            std::memcpy(mirror.pixels.data() + (y*spriteWidth + x)*4,
                        base + (y*spriteWidth + spriteWidth-1-x)*4, 4);
        mirror.plan = buildLayerPlan(mirror.pixels.data(), spriteWidth, spriteHeight);
    }
    lanternFalloff_ = lightFalloff(23*scale);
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

bool Scene::render(std::uint8_t* output,int stride,double seconds) const {
    return compose(output, stride, seconds, nullptr, false);
}

bool Scene::renderGame(std::uint8_t* output, int stride, double seconds,
                       const Game& game, bool reducedMotion) const {
    return compose(output, stride, seconds, &game, reducedMotion);
}

bool Scene::compose(std::uint8_t* output, int stride, double seconds,
                    const Game* game, bool reducedMotion) const {
    if(!output || stride<width || art_.size()!=assetSize || !std::isfinite(seconds)) return false;
    const double t=reducedMotion ? 0.0 : std::clamp(seconds,0.0,1e9);
    const Canvas c{output,stride};
    for(int y=0;y<height;++y) std::memcpy(output+std::size_t(y)*stride*4,art_.data()+std::size_t(y)*width*4,width*4);
    const PlayerState* player = game ? &game->player() : nullptr;
    const bool mirrored = player && player->facing < 0;
    const double px = player ? player->x-33 : 116;
    double settle = 0;
    if (player && player->grounded) {
        const double age = std::max(0.0, seconds-player->lastLand);
        settle = player->landImpact*std::max(0.0,1-age/.13);
    }
    const int squash = int(std::round(settle*7));
    const double py = player ? player->y-59+player->bob + double(squash)/scale : 157;
    constexpr int lightRow = 23*scale;
    const double lightX = px+(mirrored ? 9 : 57);
    const double lightY = py+double(lightRow-lightRow*squash/spriteHeight)/scale;
    water(c,t);
    if (!reducedMotion) rain(c,t,false,lightX,lightY);
    c.plan<width>(art_.data()+plate, platePlan_, 0, 0);
    const double intensity=.78+.15*std::sin(t*5.7)+.07*std::sin(t*11.2);
    // The puddle is on the foreground plate; keep its flicker inside its existing bounds.
    for(int j=0;j<5;++j) c.box(170+j*.7+std::sin(t*4.6+j*1.7)*(1+j*.55),215+j,5+j,1,0xffbc6e,static_cast<int>(intensity*(.84-j*.105)*165));
    for(const auto& b:grass) {
        const double d=b.lean+wind(t,b.x)*b.h*.3;
        for(int j=0;j<b.h;++j) { const double f=double(j)/b.h; c.box(b.x+f*f*d,b.y-j,1,1,b.color); }
    }
    const int idle=std::clamp(2+static_cast<int>(std::round(wind(t,148)*2)),0,4);
    int frame = idle;
    if (game) {
        for (const auto& b : game->beacons()) beacon(c,b.x,b.y,b.lit,t,lanternFalloff_.data());
        if (!reducedMotion) footsteps(c,*player,seconds);
        if (!player->grounded) frame = player->vy < -25 ? 13 : 14;
        else if (squash >= 3) frame = 14;
        else if (std::abs(player->vx) > 3) frame = 5 + player->walkFrame;
        if (frame >= 5) {
            const double lift = std::clamp(game->aboveGround()/34, 0.0, 1.0);
            const double foot = game->surfaceY()+1;
            const int opacity = int(104-72*lift);
            c.box(player->x-10-lift*3, foot, 20+lift*6, 1, 0x101922, opacity/2);
            c.box(player->x-7-lift*2, foot+1, 14+lift*4, 1, 0x101922, opacity);
        }
    }
    const int x = int(std::round(px*scale)), y = int(std::round(py*scale));
    if (!mirrored && frame < 5) {
        c.plan<spriteWidth>(art_.data()+2*plate+poseSize*frame, spritePlans_[frame], x, y, squash);
    } else {
        const auto& sprite = playerArt_[mirrored ? 1 : 0][frame];
        c.plan<spriteWidth>(sprite.pixels.data(),sprite.plan,x,y,squash);
    }
    c.light(int(lightX*scale),int(lightY*scale),23*scale,static_cast<int>(175*intensity),lanternFalloff_.data());
    if (!reducedMotion) {
        atmosphere(c,t);
        rain(c,t,true,lightX,lightY);
    }
    return true;
}
}
