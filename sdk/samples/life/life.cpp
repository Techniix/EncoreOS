/*
 * Life: the SDK's C++ sample (docs/native-sdk.md). Conway's Game of Life
 * on a 320 x 200 torus, drawn two pixels a cell into a Mac OS 9 window.
 *
 * Shows that native applications can be C++17 with the standard library
 * (classes, std::vector, std::thread, <chrono>, <random>): each
 * generation is computed in bands on every core, and the window title
 * shows generations per second. Click to pause or go on; press R for a
 * new random field. It installs no menus, so EncoreOS gives it the Apple
 * menu and File > Quit.
 *
 * SPDX-License-Identifier: MIT
 */
#include <Encore/Encore.h>

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <random>
#include <thread>
#include <vector>

namespace {

class Field {
public:
    static constexpr int W = 320, H = 200;

    Field() : cells_(W * H), next_(W * H) { randomize(); }

    void randomize()
    {
        std::mt19937 rng(std::random_device{}());
        std::bernoulli_distribution alive(0.28);
        for (auto &c : cells_)
            c = alive(rng);
    }

    // one generation, the rows split between all cores
    void step()
    {
        unsigned n = std::max(1u, std::thread::hardware_concurrency());
        std::vector<std::thread> workers;
        for (unsigned t = 0; t < n; t++)
            workers.emplace_back([this, t, n] { rows(H * t / n, H * (t + 1) / n); });
        for (auto &w : workers)
            w.join();
        cells_.swap(next_);
    }

    // 32-bit pixels, two per cell each way
    void paint(std::vector<uint32_t> &px) const
    {
        for (int y = 0; y < H; y++)
            for (int x = 0; x < W; x++) {
                uint32_t c = cells_[y * W + x] ? 0x00FFD040u : 0x00102030u;
                uint32_t *p = &px[(2 * y) * (2 * W) + 2 * x];
                p[0] = p[1] = p[2 * W] = p[2 * W + 1] = c;
            }
    }

private:
    void rows(int y0, int y1)
    {
        for (int y = y0; y < y1; y++)
            for (int x = 0; x < W; x++) {
                int around = 0;
                for (int dy = -1; dy <= 1; dy++)
                    for (int dx = -1; dx <= 1; dx++)
                        if (dx || dy)
                            around += cells_[((y + dy + H) % H) * W + (x + dx + W) % W];
                bool live = cells_[y * W + x];
                next_[y * W + x] = around == 3 || (live && around == 2);
            }
    }

    std::vector<uint8_t> cells_, next_;
};

void set_title(WindowPtr w, double rate)
{
    unsigned char t[64];
    t[0] = (unsigned char)std::snprintf(reinterpret_cast<char *>(t) + 1, 63,
                                        "Life - %.0f generations a second", rate);
    SetWTitle(w, t);
}

} // namespace

int main()
{
    EncoreInitToolbox();
    Rect r;
    SetRect(&r, 0, 0, 2 * Field::W, 2 * Field::H);
    OffsetRect(&r, 40, 60);
    WindowPtr win = NewCWindow(nullptr, &r, "\pLife", true, noGrowDocProc, (WindowPtr)-1, true, 0);

    Field field;
    std::vector<uint32_t> pixels(4 * Field::W * Field::H);
    bool running = true;
    int generations = 0;
    auto since = std::chrono::steady_clock::now();

    while (!EncoreQuitRequested()) {
        EventRecord ev;
        if (WaitNextEvent(everyEvent, &ev, running ? 0 : 30, nullptr)) {
            WindowPtr w;
            switch (ev.what) {
            case updateEvt:
                BeginUpdate(win);
                field.paint(pixels);
                EncoreDrawPixels(win, 0, 0, 2 * Field::W, 2 * Field::H, pixels.data(), 2 * Field::W);
                EndUpdate(win);
                break;
            case mouseDown:
                switch (FindWindow(ev.where, &w)) {
                case inContent:
                    running = !running;
                    break;
                case inDrag: {
                    Rect lim;
                    EncoreGetScreenBounds(&lim);
                    DragWindow(w, ev.where, &lim);
                    break;
                }
                case inGoAway:
                    if (TrackGoAway(w, ev.where))
                        return 0;
                    break;
                }
                break;
            case keyDown:
                if ((ev.message & charCodeMask) == 'r' || (ev.message & charCodeMask) == 'R')
                    field.randomize();
                break;
            }
        }
        if (running) {
            field.step();
            field.paint(pixels);
            EncoreDrawPixels(win, 0, 0, 2 * Field::W, 2 * Field::H, pixels.data(), 2 * Field::W);
            generations++;
            auto now = std::chrono::steady_clock::now();
            double secs = std::chrono::duration<double>(now - since).count();
            if (secs >= 1.0) {
                set_title(win, generations / secs);
                generations = 0;
                since = now;
            }
        }
    }
    return 0;
}
