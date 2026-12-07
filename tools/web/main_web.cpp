#include <SDL.h>
#include <emscripten.h>
#include <emscripten/html5.h>

#include <algorithm>
#include <cstdio>
#include <string>

#include "game/game.h"

EM_JS(void, norma_sync_save, (), {
    Module.persistProgress();
});

EM_JS(void, show_status, (const char* message), {
    Module.showGameStatus(UTF8ToString(message));
});

EM_JS(void, set_capture, (bool active), {
    Module.setGameCapture(active);
});

EM_JS(bool, escape_from_browser, (), {
    return Module.browserHandlesEscape();
});

namespace {

struct WebGame {
    SDL_Window* window = nullptr;
    SDL_GLContext context = nullptr;
    game::Game game;
    Uint64 last = 0;
    double secondsPerTick = 0.0;
    bool fullscreen = false;
    bool left = false;
    bool right = false;
    bool up = false;
    bool down = false;
};

WebGame web;

void setArrow(SDL_Scancode code, bool pressed) {
    if (code == SDL_SCANCODE_LEFT) web.left = pressed;
    if (code == SDL_SCANCODE_RIGHT) web.right = pressed;
    if (code == SDL_SCANCODE_UP) web.up = pressed;
    if (code == SDL_SCANCODE_DOWN) web.down = pressed;
}

void stop() {
    set_capture(false);
    web.game.shutdown();
    SDL_GL_DeleteContext(web.context);
    SDL_DestroyWindow(web.window);
    SDL_Quit();
    emscripten_cancel_main_loop();
    show_status("Игра закрыта. Обновите страницу, чтобы открыть меню.");
}

void onFrame() {
    SDL_Event event;
    while (SDL_PollEvent(&event)) {
        switch (event.type) {
            case SDL_QUIT:
                stop();
                return;
            case SDL_KEYDOWN:
            case SDL_KEYUP: {
                const SDL_Scancode code = event.key.keysym.scancode;
                const bool pressed = event.type == SDL_KEYDOWN;
                setArrow(code, pressed);
                if (!event.key.repeat && (code != SDL_SCANCODE_ESCAPE || !escape_from_browser()))
                    web.game.onKey(code, pressed);
                break;
            }
            default:
                break;
        }
    }

    if (web.game.wantsQuit()) {
        stop();
        return;
    }

    const bool fullscreen = web.game.settings().fullscreen;
    if (fullscreen != web.fullscreen) {
        web.fullscreen = fullscreen;
        SDL_SetWindowFullscreen(web.window, fullscreen ? SDL_WINDOW_FULLSCREEN_DESKTOP : 0);
    }

    const Uint64 now = SDL_GetPerformanceCounter();
    const float dt = static_cast<float>(std::min(0.05, (now - web.last) * web.secondsPerTick));
    web.last = now;
    const float dx = static_cast<float>(web.right) - static_cast<float>(web.left);
    const float dy = static_cast<float>(web.down) - static_cast<float>(web.up);
    if (dx || dy) web.game.onMouseMove(dx * dt * 460.0f, dy * dt * 460.0f);
    web.game.update(dt);

    int width = 0, height = 0;
    SDL_GL_GetDrawableSize(web.window, &width, &height);
    if (width > 0 && height > 0) {
        web.game.render(width, height);
        SDL_GL_SwapWindow(web.window);
    }
}

} // namespace

extern "C" {
EMSCRIPTEN_KEEPALIVE void norma_mouse_move(float dx, float dy) {
    web.game.onMouseMove(dx, dy);
}

EMSCRIPTEN_KEEPALIVE void norma_mouse_press() {
    web.game.onMouseButton(true);
    web.game.onMouseButton(false);
}

EMSCRIPTEN_KEEPALIVE void norma_escape() {
    web.game.onKey(SDL_SCANCODE_ESCAPE, true);
    web.game.onKey(SDL_SCANCODE_ESCAPE, false);
}
}

int main() {
    if (SDL_Init(SDL_INIT_VIDEO | SDL_INIT_AUDIO | SDL_INIT_EVENTS | SDL_INIT_TIMER) != 0) {
        std::fprintf(stderr, "%s\n", SDL_GetError());
        show_status("Не удалось запустить игру. Откройте файл в Chrome, Edge или Firefox.");
        return 1;
    }
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 3);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 0);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_ES);
    SDL_GL_SetAttribute(SDL_GL_DEPTH_SIZE, 24);
    web.window = SDL_CreateWindow("В пределах нормы", SDL_WINDOWPOS_CENTERED,
                                  SDL_WINDOWPOS_CENTERED, 1280, 720, SDL_WINDOW_OPENGL);
    web.context = web.window ? SDL_GL_CreateContext(web.window) : nullptr;
    if (!web.context) {
        std::fprintf(stderr, "%s\n", SDL_GetError());
        show_status("WebGL 2 недоступен. Откройте файл в браузере с поддержкой WebGL 2.");
        return 1;
    }

    game::Options options;
    options.dataDir = "/data/";
    options.saveDir = "/progress/";
    std::string error;
    if (!web.game.init(options, &error)) {
        std::fprintf(stderr, "%s\n", error.c_str());
        show_status("Не удалось загрузить ресурсы игры.");
        return 1;
    }

    web.last = SDL_GetPerformanceCounter();
    web.secondsPerTick = 1.0 / SDL_GetPerformanceFrequency();
    set_capture(true);
    emscripten_set_main_loop(onFrame, 0, false);
    return 0;
}
