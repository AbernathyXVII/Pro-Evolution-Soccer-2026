/*
 * The display's smoke test: open the window, present a moving gradient at the
 * console's size for two seconds, then pictures of the GPU's own through the
 * queue (PresentImageAt) as their size changes; close. Exit status 0 when every
 * frame was presented; prints the GPU it ran on.
 */

#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <vector>

#include <SDL3/SDL.h>

#include "ps2gpu/display.h"
#include "ps2gpu/gs_renderer.h"

/* Sixty pictures, each a millisecond ahead of its time and of another size than
   the one before, still waiting then: every one is shown. */
bool Queue(ps2gpu::Display& display) {
    std::string error;
    ps2gpu::Gpu* gpu = display.SharedGpu();
    auto renderer = gpu ? ps2gpu::CreateGsRenderer(*gpu, &error) : nullptr;
    if (!renderer) return false;
    ps2gpu::GsDrawState state;
    state.fbp = 0x10;
    state.fbw = 1;
    state.width = state.height = 64;
    state.scissor_x1 = state.scissor_y1 = 63;
    const ps2gpu::GsVertex v[3] = {{0, 0, 0, 0xFF, 0x80, 0, 0x80, 0, 0, 1},
                                   {64, 0, 0, 0xFF, 0x80, 0, 0x80, 0, 0, 1},
                                   {0, 64, 0, 0xFF, 0x80, 0, 0x80, 0, 0, 1}};
    renderer->DrawTriangles(state, v, 3);
    renderer->Flush();
    std::uint64_t image = 0;
    int layout = 0;
    std::uint32_t w = 0, h = 0;
    if (!renderer->DisplayTarget(0x10, 1, 0, &image, &layout, &w, &h)) return false;
    display.TakePacing();
    for (int i = 0; i < 60 && display.Pump(); ++i) {
        const std::chrono::nanoseconds now = std::chrono::steady_clock::now().time_since_epoch();
        display.PresentImageAt(image, layout, i % 2 ? w / 2 : w, h, std::uint64_t(now.count()) + 1000000);
    }
    SDL_Delay(200);
    const auto shown = display.TakePacing().presents;
    std::printf("queued 60 pictures, %d shown\n", int(shown));
    return shown == 60;
}

int main(int, char**) {
    std::string error;
    auto display = ps2gpu::CreateVulkanDisplay("ps2gpu smoke test", 1280, 896, &error);
    if (!display) {
        std::printf("display: %s\n", error.c_str());
        return 1;
    }
    std::printf("display: %s\n", display->Describe().c_str());
    display->Show();
    const std::uint32_t w = 640, h = 448;
    std::vector<std::uint32_t> pixels(std::size_t(w) * h);
    int frames = 0;
    for (; frames < 120; ++frames) {
        if (!display->Pump()) break;
        for (std::uint32_t y = 0; y < h; ++y)
            for (std::uint32_t x = 0; x < w; ++x)
                pixels[y * w + x] = 0xFF000000u | ((x + frames * 4) & 0xFF) << 16 | (y & 0xFF) << 8 | 0x40;
        if (!display->Present(pixels.data(), w, h)) {
            std::printf("present failed at frame %d\n", frames);
            return 1;
        }
        SDL_Delay(16);
    }
    std::printf("presented %d frames\n", frames);
    if (!Queue(*display)) {
        std::printf("the queue stopped\n");
        std::fflush(stdout);
        std::_Exit(1);              // (its thread may never end: not waited for)
    }
    return frames == 120 ? 0 : 1;
}
