#include "engine/platform/window.h"

#include <windows.h>

#include <SDL3/SDL.h>

namespace fc::platform {

Window::~Window() { destroy(); }

bool Window::create(const WindowDesc& desc, std::string& error) {
  if (!SDL_InitSubSystem(SDL_INIT_VIDEO)) {
    error = std::string("SDL_InitSubSystem(VIDEO) failed: ") + SDL_GetError();
    return false;
  }
  sdl_inited_ = true;
  // Alt+F4 is handled by the game (exit prompt), not by the window system.
  SDL_SetHint(SDL_HINT_WINDOWS_CLOSE_ON_ALT_F4, "0");

  SDL_WindowFlags flags = 0;
  if (desc.hidden) flags |= SDL_WINDOW_HIDDEN;
  window_ = SDL_CreateWindow(desc.title.c_str(), desc.width, desc.height, flags);
  if (!window_) {
    error = std::string("SDL_CreateWindow failed: ") + SDL_GetError();
    return false;
  }
  // FIX2 (found by the hardware run): SDL3 sends SDL_EVENT_TEXT_INPUT only after
  // SDL_StartTextInput. The original window gets WM_CHAR all the time (the name window, chat), so
  // typed text is switched on for the window's whole life; without it no key typed into an edit box
  // arrived (only the scenario runner's injected text did).
  (void)SDL_StartTextInput(window_);
  width_ = desc.width;
  height_ = desc.height;
  active_ = true;
  return true;
}

bool Window::set_icon_file(const std::wstring& path, std::string& error) {
  HWND h = hwnd();
  if (!h) {
    error = "no window";
    return false;
  }
  HICON icon_b = static_cast<HICON>(LoadImageW(nullptr, path.c_str(), IMAGE_ICON, GetSystemMetrics(SM_CXICON),
                                            GetSystemMetrics(SM_CYICON), LR_LOADFROMFILE));
  HICON icon_s = static_cast<HICON>(LoadImageW(nullptr, path.c_str(), IMAGE_ICON, GetSystemMetrics(SM_CXSMICON),
                                              GetSystemMetrics(SM_CYSMICON), LR_LOADFROMFILE));
  if (!icon_b || !icon_s) {
    error = "LoadImage failed (" + std::to_string(GetLastError()) + ")";
    if (icon_b) DestroyIcon(icon_b);
    if (icon_s) DestroyIcon(icon_s);
    return false;
  }
  SetClassLongPtrW(h, GCLP_HICON, reinterpret_cast<LONG_PTR>(icon_b));
  SetClassLongPtrW(h, GCLP_HICONSM, reinterpret_cast<LONG_PTR>(icon_s));
  SendMessageW(h, WM_SETICON, ICON_BIG, reinterpret_cast<LPARAM>(icon_b));
  SendMessageW(h, WM_SETICON, ICON_SMALL, reinterpret_cast<LPARAM>(icon_s));
  if (icon_big_) DestroyIcon(static_cast<HICON>(icon_big_));
  if (icon_small_) DestroyIcon(static_cast<HICON>(icon_small_));
  icon_big_ = icon_b;
  icon_small_ = icon_s;
  return true;
}

void Window::destroy() {
  if (window_) {
    SDL_DestroyWindow(window_);
    window_ = nullptr;
  }
  if (icon_big_) DestroyIcon(static_cast<HICON>(icon_big_));
  if (icon_small_) DestroyIcon(static_cast<HICON>(icon_small_));
  icon_big_ = icon_small_ = nullptr;
  if (sdl_inited_) {
    SDL_QuitSubSystem(SDL_INIT_VIDEO);
    sdl_inited_ = false;
  }
}

bool Window::pump_events() {
  bool keep_running = true;
  SDL_Event ev;
  while (SDL_PollEvent(&ev)) {
    if (event_hook_) event_hook_(ev);
    if (handler_) handler_(ev);
    switch (ev.type) {
      case SDL_EVENT_QUIT:
      case SDL_EVENT_WINDOW_CLOSE_REQUESTED:
        keep_running = false;
        break;
      case SDL_EVENT_WINDOW_FOCUS_GAINED:
        active_ = true;
        break;
      case SDL_EVENT_WINDOW_FOCUS_LOST:
        active_ = false;
        break;
      default:
        break;
    }
  }
  return keep_running;
}

HWND__* Window::hwnd() const {
  if (!window_) return nullptr;
  return static_cast<HWND>(SDL_GetPointerProperty(SDL_GetWindowProperties(window_),
                                                  SDL_PROP_WINDOW_WIN32_HWND_POINTER, nullptr));
}

bool another_instance_running() { return FindWindowW(nullptr, L"FishingChamp") != nullptr; }

}  // namespace fc::platform
