#include <SDL3/SDL.h>

#include <cstdio>
#include <string_view>

namespace {

int report_error(const char* operation, bool unavailable) {
    std::fprintf(stderr, "%s: %s\n", operation, SDL_GetError());
    return unavailable ? 77 : 1;
}

}  // namespace

int main() {
    if (!SDL_Init(SDL_INIT_VIDEO | SDL_INIT_AUDIO)) {
        return report_error("SDL_Init", true);
    }

    SDL_Window* window = SDL_CreateWindow(
        "nWiiURecomp frontend smoke test", 320, 180,
        SDL_WINDOW_HIDDEN | SDL_WINDOW_RESIZABLE);
    if (window == nullptr) {
        const int result = report_error("SDL_CreateWindow", true);
        SDL_Quit();
        return result;
    }

    SDL_Renderer* renderer = SDL_CreateRenderer(window, "vulkan");
    if (renderer == nullptr) {
        const int result = report_error("SDL_CreateRenderer(vulkan)", true);
        SDL_DestroyWindow(window);
        SDL_Quit();
        return result;
    }
    if (const char* name = SDL_GetRendererName(renderer);
        name == nullptr || std::string_view(name) != "vulkan") {
        std::fprintf(stderr, "SDL renderer did not select Vulkan\n");
        SDL_DestroyRenderer(renderer);
        SDL_DestroyWindow(window);
        SDL_Quit();
        return 1;
    }
    if (!SDL_SetRenderDrawColor(renderer, 12, 34, 56, 255) ||
        !SDL_RenderClear(renderer)) {
        const int result = report_error("SDL_RenderClear", false);
        SDL_DestroyRenderer(renderer);
        SDL_DestroyWindow(window);
        SDL_Quit();
        return result;
    }
    SDL_RenderPresent(renderer);

    SDL_AudioSpec spec{};
    spec.format = SDL_AUDIO_S16;
    spec.channels = 2;
    spec.freq = 48000;
    SDL_AudioStream* audio = SDL_OpenAudioDeviceStream(
        SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, &spec, nullptr, nullptr);
    if (audio == nullptr || !SDL_ResumeAudioStreamDevice(audio)) {
        const int result = report_error("SDL audio stream", true);
        SDL_DestroyAudioStream(audio);
        SDL_DestroyRenderer(renderer);
        SDL_DestroyWindow(window);
        SDL_Quit();
        return result;
    }

    SDL_DestroyAudioStream(audio);
    SDL_DestroyRenderer(renderer);
    SDL_DestroyWindow(window);
    SDL_Quit();
    std::puts("PASS: SDL Vulkan window and audio stream initialized");
    return 0;
}
