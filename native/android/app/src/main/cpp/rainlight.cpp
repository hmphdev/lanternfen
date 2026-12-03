#include "rainlight.hpp"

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
        for (int i = 0; i < 3; ++i) {
            const int v = (rgb >> (16 - 8*i)) & 255;
            p[i] = static_cast<std::uint8_t>((v*a + p[i]*(255-a) + 127)/255);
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
              int x, int y) const {
        auto* origin = out + (std::size_t(y) * stride + x) * 4;
        for (std::size_t k = 0; k < entries.size(); k += 2) {
            const std::uint32_t offset = entries[k];
            const std::uint32_t length = entries[k+1];
            const auto* from = src + std::size_t(offset)*4;
            auto* to = origin + (std::size_t(offset/layerWidth)*stride + offset%layerWidth)*4;
            if (length) {
                std::memcpy(to, from, std::size_t(length)*4);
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
        for (int y=-radius; y<=radius; ++y) for (int x=-radius; x<=radius; ++x) {
            const int d2 = x*x+y*y;
            if (d2 >= radius*radius) continue;
            const double f = falloff[d2];
            auto* p = out + (std::size_t(cy+y)*stride+cx+x)*4; // callers keep light inside the frame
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

void rain(const Canvas& c,double t,bool near) {
    Seeds rng;
    for(int i=0; i<145; ++i) {
        const int x=rng.range(0,sceneWidth-1), y=rng.range(0,sceneHeight-1);
        const double pace=rng.unit();
        const int len=rng.range(3,9);
        if((pace>.78)!=near) continue;
        const double yy=wrap(y+t*(64+pace*86),sceneHeight), xx=wrap(x-t*(13+pace*31),sceneWidth);
        if(!near && xx<69 && yy<180) continue;
        const double lit=std::max(0.0,1-std::hypot(xx-173,yy-180)/31);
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
}

bool CoverViewport::resize(int viewportWidth, int viewportHeight, double magnification,
                           double centerX, double centerY) {
    if (viewportWidth < 1 || viewportHeight < 1 || viewportWidth > 4096 || viewportHeight > 4096 ||
        !std::isfinite(magnification) || !std::isfinite(centerX) || !std::isfinite(centerY) ||
        magnification < 1 || magnification > 4 || centerX < 0 || centerX > 1 || centerY < 0 || centerY > 1) return false;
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
    auto columns = map(viewportWidth, width, .5, centerX);
    auto rows = map(viewportHeight, height, .64, centerY);
    columns_.swap(columns);
    rows_.swap(rows);
    return true;
}

bool CoverViewport::blit(const std::uint8_t* source, int sourceStride,
                         std::uint8_t* output, int outputStride) const {
    const int w = static_cast<int>(columns_.size());
    if (!source || !output || sourceStride < width || outputStride < w || w == 0 || rows_.empty()) return false;
    int previous = -1;
    for (int y : rows_) {
        if (previous == y) {
            std::memcpy(output, output-std::size_t(outputStride)*4, w*4);
        } else {
            const auto* row = source+std::size_t(y)*sourceStride*4;
            for (int x=0; x<w; ++x) std::memcpy(output+x*4, row+columns_[x]*4, 4);
        }
        previous = y;
        output += std::size_t(outputStride)*4;
    }
    return true;
}

Scene::Scene(std::vector<std::uint8_t> art) : art_(std::move(art)) {
    if (art_.size() != assetSize) return; // render() will reject it
    platePlan_ = buildLayerPlan(art_.data()+plate, width, height);
    for (int pose = 0; pose < 5; ++pose)
        spritePlans_[pose] = buildLayerPlan(art_.data()+2*plate+poseSize*pose, spriteWidth, spriteHeight);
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
    if(!output || stride<width || art_.size()!=assetSize || !std::isfinite(seconds)) return false;
    const double t=std::clamp(seconds,0.0,1e9);
    const Canvas c{output,stride};
    for(int y=0;y<height;++y) std::memcpy(output+std::size_t(y)*stride*4,art_.data()+std::size_t(y)*width*4,width*4);
    water(c,t);
    rain(c,t,false);
    c.plan<width>(art_.data()+plate, platePlan_, 0, 0);
    const double intensity=.78+.15*std::sin(t*5.7)+.07*std::sin(t*11.2);
    // The puddle is on the foreground plate; keep its flicker inside its existing bounds.
    for(int j=0;j<5;++j) c.box(170+j*.7+std::sin(t*4.6+j*1.7)*(1+j*.55),215+j,5+j,1,0xffbc6e,static_cast<int>(intensity*(.84-j*.105)*165));
    for(const auto& b:grass) {
        const double d=b.lean+wind(t,b.x)*b.h*.3;
        for(int j=0;j<b.h;++j) { const double f=double(j)/b.h; c.box(b.x+f*f*d,b.y-j,1,1,b.color); }
    }
    const int pose=std::clamp(2+static_cast<int>(std::round(wind(t,148)*2)),0,4);
    c.plan<spriteWidth>(art_.data()+2*plate+poseSize*pose, spritePlans_[pose], 116*scale, 157*scale);
    c.light(173*scale,180*scale,23*scale,static_cast<int>(175*intensity),lanternFalloff_.data());
    atmosphere(c,t);
    rain(c,t,true);
    return true;
}
}
