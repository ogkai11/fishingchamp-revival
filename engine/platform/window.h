// The game window (SDL3) and the event pump.
//
// WinMain (R02 §2.1 step 10): the original registers a window
// class and calls CreateWindowEx with a 1024x768 client area titled
// "FishingChamp". SDL3 owns the window here; the renderer takes its HWND.
#pragma once

#include <cstdint>
#include <functional>
#include <string>

struct SDL_Window;
struct HWND__;
union SDL_Event;

namespace fc::platform {

inline constexpr int kWindowWidth = 1024;   // CreateWindowEx
inline constexpr int kWindowHeight = 768;   // CreateWindowEx
inline constexpr const char* kWindowTitle = "FishingChamp";  // FindWindow/CreateWindowEx

struct WindowDesc {
  int width = kWindowWidth;
  int height = kWindowHeight;
  std::string title = kWindowTitle;
  bool hidden = false;  // --hidden: never shown (automation)
};

class Window {
 public:
  Window() = default;
  ~Window();
  Window(const Window&) = delete;
  Window& operator=(const Window&) = delete;

  // Initialises SDL video and creates the window. Returns false and fills `error` on failure.
  bool create(const WindowDesc& desc, std::string& error);
  void destroy();

  // Drains pending events. Returns false once the user asked to close the window.
  // Every event is also passed to the event handler, if one is set (input, G1).
  bool pump_events();
  // Optional observer called with every event pump_events() drains (debug overlay input).
  void set_event_hook(std::function<void(const SDL_Event&)> hook) { event_hook_ = std::move(hook); }
  void set_event_handler(std::function<void(const SDL_Event&)> handler) { handler_ = std::move(handler); }

  // L9: the window and taskbar icon from an .ico file (the game folder's FishingChamp.ico; the
  // original's WinMain registers its class with LoadIconA(hInstance, 0x69), the exe's own
  // icon resource). Sets the class icons (GCLP_HICON / GCLP_HICONSM) and WM_SETICON big/small.
  bool set_icon_file(const std::wstring& path, std::string& error);

  HWND__* hwnd() const;
  SDL_Window* sdl() const { return window_; }
  int width() const { return width_; }
  int height() const { return height_; }
  // True while the window has input focus (the original only renders while active).
  bool active() const { return active_; }

 private:
  SDL_Window* window_ = nullptr;
  int width_ = 0;
  int height_ = 0;
  bool active_ = true;
  bool sdl_inited_ = false;
  void* icon_big_ = nullptr;    // HICON (destroyed with the window)
  void* icon_small_ = nullptr;
  std::function<void(const SDL_Event&)> event_hook_;
  std::function<void(const SDL_Event&)> handler_;
};

// step 1: FindWindow("FishingChamp") -> quit silently if another copy runs.
// Matches by window title, so it also sees a running original client.
bool another_instance_running();

}  // namespace fc::platform
