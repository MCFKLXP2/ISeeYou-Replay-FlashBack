#pragma once
// Design units and vector artwork for the ReplayBridge window.
#include <gdiplus.h>
#include <initializer_list>
#include <cmath>

namespace rb::art {
using namespace Gdiplus;
using Ink = unsigned;
constexpr Ink ink = 0x162b45, muted = 0x526981, light = 0x698096,
    line = 0xdfe7ee, blue = 0x2266dc, mint = 0x087961, paper = 0xffffff;
constexpr REAL width = 920, height = 636;
inline Color color(Ink c, BYTE alpha = 255) { return Color(alpha, BYTE(c >> 16), BYTE(c >> 8), BYTE(c)); }

struct Canvas {
    Graphics& g;
    void box(RectF a, Ink c, BYTE alpha = 255) {
        SolidBrush brush(color(c, alpha));
        g.FillRectangle(&brush, a);
    }
    void path(std::initializer_list<PointF> points, Ink c, REAL weight = 1.7f) {
        Pen pen(color(c), weight);
        pen.SetLineCap(LineCapRound, LineCapRound, DashCapRound);
        pen.SetLineJoin(LineJoinRound);
        g.DrawLines(&pen, points.begin(), int(points.size()));
    }
    void polygon(std::initializer_list<PointF> points, Ink c) {
        SolidBrush brush(color(c));
        g.FillPolygon(&brush, points.begin(), int(points.size()));
    }
    void disk(REAL x, REAL y, REAL radius, Ink c, BYTE alpha = 255) {
        SolidBrush brush(color(c, alpha));
        g.FillEllipse(&brush, x-radius, y-radius, radius*2, radius*2);
    }
    void card(RectF a, REAL r, Ink fill, Ink stroke = 0, bool dashed = false) {
        GraphicsPath p;
        REAL d = 2*r, x = a.X, y = a.Y, u = a.GetRight()-d, v = a.GetBottom()-d;
        p.AddArc(x, y, d, d, 180, 90); p.AddArc(u, y, d, d, 270, 90);
        p.AddArc(u, v, d, d, 0, 90); p.AddArc(x, v, d, d, 90, 90); p.CloseFigure();
        SolidBrush brush(color(fill));
        g.FillPath(&brush, &p);
        if (stroke) {
            Pen pen(color(stroke), dashed ? 1.5f : 1.f);
            if (dashed) { const REAL dash[]{4,3}; pen.SetDashPattern(dash, 2); }
            g.DrawPath(&pen, &p);
        }
    }
    // Layout and ellipsis are applied after selecting the CJK font; do not truncate UTF-16 ourselves.
    void text(const std::wstring& s, RectF area, REAL size = 14, Ink c = ink, bool bold = false,
              StringAlignment align = StringAlignmentNear, bool file = false) {
        Font f(L"Microsoft YaHei UI", size, bold ? FontStyleBold : FontStyleRegular, UnitPixel);
        StringFormat fmt;
        fmt.SetAlignment(align); fmt.SetLineAlignment(StringAlignmentCenter);
        fmt.SetFormatFlags(StringFormatFlagsNoWrap);
        fmt.SetTrimming(file ? StringTrimmingEllipsisPath : StringTrimmingEllipsisCharacter);
        SolidBrush brush(color(c));
        g.DrawString(s.c_str(), int(s.size()), &f, area, &fmt, &brush);
    }
    enum Symbol { Logo, Upload, File, Folder, Lock, Layers, Clean, Cube, Play, Stop, Check, Info, Arrow, Warning };
    void symbol(Symbol type, REAL x, REAL y, Ink c, Ink accent, REAL scale = 1) {
        auto save = g.Save(); g.TranslateTransform(x, y); g.ScaleTransform(scale, scale);
        switch (type) {
        case Logo:
            polygon({{0,6},{10,0},{23,7},{13,13}},accent);
            polygon({{0,8},{10,14},{10,24},{0,18}},0x4098ff);
            polygon({{12,14},{23,9},{23,18},{12,24}},c); break;
        case Upload:
            path({{3,15},{3,20},{21,20},{21,15}},c,2);
            path({{12,14},{12,3}},c,2); path({{7,8},{12,3},{17,8}},c,2); break;
        case File:
            polygon({{5,1},{14,1},{20,7},{20,23},{5,23}},c);
            polygon({{14,1},{14,7},{20,7}},accent); polygon({{10,9},{16,13},{10,17}},paper); break;
        case Folder:
            polygon({{2,5},{10,5},{12,7},{21,7},{21,20},{2,20}},accent);
            path({{2,10},{21,10},{21,7},{12,7},{10,5},{2,5},{2,20},{21,20},{21,10}},c); break;
        case Lock:
            path({{7,10},{7,7},{8,4},{10,3},{14,3},{16,4},{17,7},{17,10}},c,2);
            card({4,9,16,13},3,c); disk(12,15,2,accent); break;
        case Layers:
            polygon({{1,8},{12,2},{23,8},{12,14}},accent);
            path({{2,13},{12,18},{22,13}},c,2); path({{2,17},{12,22},{22,17}},c,2); break;
        case Clean:
            polygon({{9,4},{12,11},{19,14},{12,17},{9,24},{6,17},{0,14},{6,11}},c);
            polygon({{18,0},{20,4},{24,6},{20,8},{18,12},{16,8},{12,6},{16,4}},accent); break;
        case Cube:
            polygon({{2,7},{12,1},{22,7},{12,13}},accent);
            path({{2,7},{12,1},{22,7},{22,18},{12,23},{2,18},{2,7},{12,13},{22,7}},c);
            path({{12,13},{12,23}},c); break;
        case Play: polygon({{6,3},{21,12},{6,21}},c); break;
        case Stop: card({4,4,16,16},3,c); break;
        case Check: path({{4,13},{10,19},{21,6}},c,2.6f); break;
        case Warning: case Info:
            disk(12,12,10,c);
            if (type == Warning) { path({{12,7},{12,13}},accent,2); disk(12,17,1.2f,accent); }
            else { disk(12,7,1.2f,accent); path({{12,11},{12,17}},accent,2); }
            break;
        case Arrow:
            path({{3,12},{21,12}},c,2); path({{15,6},{21,12},{15,18}},c,2); break;
        }
        g.Restore(save);
    }

    // Original pixel-art panorama. Draw in integer sky coordinates to keep the silhouettes crisp.
    void panorama() {
        auto state = g.Save();
        g.SetClip(RectF(0,0,width,146));
        LinearGradientBrush sky(PointF(397,0),PointF(width,0),color(0xe9f4ff),color(0xa2defc));
        sky.SetWrapMode(WrapModeTileFlipXY);
        box({0,0,398,146},0xe9f4ff); g.FillRectangle(&sky,397.f,0.f,width-397,146.f);
        disk(738,53,46,paper,40); disk(738,53,35,paper,65); disk(738,53,25,0xfff8d4);
        g.SetSmoothingMode(SmoothingModeNone);
        auto cloud = [&](REAL x, REAL y, REAL z) {
            auto tmp = g.Save(); g.TranslateTransform(x,y); g.ScaleTransform(z,z);
            box({0,12,86,6},paper,177); box({11,6,45,6},paper,177);
            box({24,0,25,6},paper,177); box({61,8,14,4},paper,177);
            box({-17,22,32,3},paper,125); g.Restore(tmp);
        };
        cloud(496,34,.9f); cloud(779,17,.7f); cloud(634,20,.4f); cloud(691,60,.52f);
        for (int i=0;i<51;i++) {
            REAL x = 420.f+10*i;
            REAL y = 118.f - 6.f*std::round(2.f+2.f*std::sin(.39f*i-2)+1.2f*std::sin(.75f*i)+i*.073f);
            box({x,y,10,146-y},0x94cbec);
            if (y<73) box({x,y,10,8},0xf5fcff);
        }
        auto pine = [&](REAL x,REAL y,REAL z, Ink shade, Ink sun) {
            auto tmp = g.Save(); g.TranslateTransform(x,y); g.ScaleTransform(z,z);
            box({-3,-17,6,18},0x6b5770);
            for (int n=0;n<3;n++) {
                REAL bottom = -9.f - n*12, w = 18.f - n*4;
                box({-w,bottom-8,2*w,8},shade); box({4-w,bottom-15,2*w-8,7},shade);
                box({-w,bottom-8,w-2,5},sun); box({4-w,bottom-15,w-2,7},sun);
            }
            box({-3,-56,6,9},sun); g.Restore(tmp);
        };
        for (int i=0;i<26;i++) {
            REAL x=463.f+i*19, y=125.f-5*std::round(2*std::sin(i*.38f-1)+1.f);
            box({x,y,20,146-y},0x63b3d8);
            pine(x+10,y+4,.27f+(i*7%11)*.033f,0x69b6d7,0x82c6dd);
        }
        box({548,122,345,24},0x66cddf);
        for (int i=0;i<20;i++) box({550.f+i*17,124.f+i*7%22,7.f+(i*13%22),2},0xc4feef);
        // Two stone piers and a plank deck with timber arches across the river.
        for (int x0: {637,773}) {
            REAL x = REAL(x0);
            box({x,95,13,35},0x596181); box({x,95,5,35},0x9692a1);
            box({x+13,98,8,12},0x675773); box({x-8,98,8,12},0x675773);
            box({x-3,123,19,8},0x475d77);
        }
        box({605,94,213,7},0x644862); box({605,91,213,4},0xffb65b);
        for (int x0=610;x0<814;x0+=17) {
            REAL x=REAL(x0); box({x,78,4,16},0x865066); box({x,78,2,16},0xff9a55);
        }
        box({606,79,208,3},0xb85c42); box({606,78,208,2},0xffb75a);
        for (int x0: {640,776}) {
            REAL x=REAL(x0); box({x,71,7,25},0x814461); box({x,71,4,24},0xcc7143);
            box({x-2,63,11,10},0x8a4a4d); box({x,64,7,7},0xfff7aa); box({x-4,60,15,4},0x3f5673);
        }
        auto cliff = [&](REAL x, REAL y, REAL w, Ink grass, Ink face) {
            box({x,y,w,146-y},face); box({x,y,w,11},0x30996f); box({x,y,w,6},grass);
            for (int i=0;i<int(w)-6;i+=12) {
                box({x+i, y+10, 7, 2.f+i%7},0x30996f);
                box({x+i, y+18+(i*7%19), 6, 6},0x385b73,135);
            }
        };
        cliff(488,127,135,0x97d878,0x53647e); cliff(547,110,61,0x92e17e,0x586481);
        cliff(565,91,60,0xb3ef74,0x687390); cliff(586,117,46,0x7ad776,0x506082);
        pine(578,91,.87f,0x147e73,0x21b789); pine(548,112,.62f,0x258694,0x35b099);
        cliff(789,108,134,0x8cdd71,0x485676); cliff(808,89,115,0xb3ef74,0x5b687e);
        cliff(844,72,80,0x80de71,0x375477); pine(862,73,.88f,0x146b69,0x16a379);
        pine(901,74,1.26f,0x166078,0x228e88); pine(833,90,.57f,0x187c75,0x23ad86);
        cliff(852,117,75,0x75d895,0x334666); pine(876,118,.86f,0x105a63,0x138774);
        box({604,57,3,34},0x835367); box({607,57,19,12},0xff6947); box({626,61,9,9},0xe05247);
        box({615,84,3,7},0x26765c); box({614,82,5,4},0xffb955);
        box({813,82,3,7},0x26765c); box({812,80,5,4},0xff7861);
        for (int i:{0,1,2}) {
            REAL x=665.f+i*15, y=i==1 ? 31.f : 39.f;
            box({x,y,4,2},0x497d9d); box({x+4,y+2,3,2},0x497d9d); box({x+7,y,4,2},0x497d9d);
        }
        LinearGradientBrush fade(PointF(397,0),PointF(551,0),color(0xe9f4ff),color(0xe9f4ff,0));
        g.FillRectangle(&fade,397.f,0.f,154.f,146.f);
        g.Restore(state);
    }
};
} // namespace rb::art
