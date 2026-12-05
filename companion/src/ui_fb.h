#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include <orbis/VideoOut.h>
#include <orbis/libkernel.h>
#include <proto-include.h>

#include "installer.h"

namespace ps4guard::companion {

enum class UiScreen {
    Dashboard,
    ConfirmUninstall,
    UninstallDone
};

enum class PsButton {
    Cross,
    Circle,
    Triangle,
    Square
};

enum class StatusKind {
    Ok,
    Warn,
    Error,
    Info
};

class FbUi {
public:
    static constexpr int kWidth = 1920;
    static constexpr int kHeight = 1080;

    FbUi() = default;
    ~FbUi();

    bool init();
    void render(const CompanionStatus& st,
                UiScreen screen,
                const std::string& banner_msg,
                bool banner_is_error,
                bool busy);

private:
    bool init_font();
    bool set_font_size(int px_size);

    void blend_pixel(int x, int y, std::uint32_t argb, std::uint8_t alpha);
    void draw_background();
    void fill_rect(int x, int y, int w, int h, std::uint32_t argb);
    void fill_rounded_rect(int x, int y, int w, int h, int radius, std::uint32_t argb);
    void draw_rounded_border(int x, int y, int w, int h, int radius, float thickness,
                             std::uint32_t argb);

    void draw_circle_aa(float cx, float cy, float radius, std::uint32_t argb,
                        std::uint8_t max_alpha = 255);
    void draw_ring_aa(float cx, float cy, float radius, float thickness, std::uint32_t argb,
                      std::uint8_t max_alpha = 255);
    void draw_line_aa(float x0, float y0, float x1, float y1, float half_width, std::uint32_t argb,
                      std::uint8_t max_alpha = 255);

    void draw_ps_button(int cx, int cy, int radius, PsButton btn);
    void draw_status_icon(int cx, int cy, int radius, StatusKind kind);
    void draw_shield_icon(int cx, int cy, int height);

    int measure_text_width(const std::string& text, int px_size, bool bold = false);
    void draw_text_baseline(int x, int baseline_y, const std::string& text, int px_size,
                            std::uint32_t argb, bool bold = false);
    void draw_text(int x, int y, const std::string& text, int px_size, std::uint32_t argb,
                   bool bold = false);
    void draw_text_vcentered(int x, int cy, const std::string& text, int px_size,
                             std::uint32_t argb, bool bold = false);
    void draw_text_centered(int cx, int y, const std::string& text, int px_size,
                            std::uint32_t argb, bool bold = false);
    void draw_text_centered_v(int cx, int cy, const std::string& text, int px_size,
                              std::uint32_t argb, bool bold = false);
    std::vector<std::string> wrap_text(const std::string& text, int px_size, int max_width,
                                       int max_lines, bool bold = false);

    int draw_pill(int x, int cy, const std::string& text, int px_size, std::uint32_t bg,
                  std::uint32_t border, std::uint32_t fg, bool bold = true);
    int draw_button_legend(int x, int cy, PsButton btn, const std::string& label, int px_size,
                           std::uint32_t fg);
    void draw_qr_code(int cx, int y, int frame_size, const std::string& url);

    void present();

    std::uint32_t* active_pixels() {
        return reinterpret_cast<std::uint32_t*>(frame_buffers_[active_idx_]);
    }

    int video_handle_ = -1;
    OrbisKernelEqueue flip_queue_{};
    OrbisVideoOutBufferAttribute buf_attr_{};
    void* video_mem_ = nullptr;
    off_t direct_mem_off_ = 0;
    std::size_t direct_mem_size_ = 0;
    char* frame_buffers_[2] = {nullptr, nullptr};
    int active_idx_ = 0;
    std::int64_t frame_id_ = 1;

    FT_Library ft_lib_ = nullptr;
    FT_Face ft_face_ = nullptr;
    std::string font_bytes_;
    bool ft_ready_ = false;
    int current_ft_px_ = 0;
};

}  // namespace ps4guard::companion
