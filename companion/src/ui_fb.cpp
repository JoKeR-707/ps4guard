#include "ui_fb.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <fcntl.h>
#include <unistd.h>

#include <orbis/Sysmodule.h>

#include "font8x8.h"

extern "C" {
#include "qrcodegen.h"
}

namespace ps4guard::companion {

namespace {

constexpr std::uint32_t kBgTop = 0xFF0C1324;
constexpr std::uint32_t kBgBottom = 0xFF070B14;
constexpr std::uint32_t kBarBg = 0xFF0E1628;
constexpr std::uint32_t kCardBg = 0xFF111A2C;
constexpr std::uint32_t kRowBg = 0xFF162238;
constexpr std::uint32_t kBorder = 0xFF22324D;
constexpr std::uint32_t kBorderSubtle = 0xFF1B2940;

constexpr std::uint32_t kText = 0xFFF1F5F9;
constexpr std::uint32_t kTextSoft = 0xFFCBD5E1;
constexpr std::uint32_t kMuted = 0xFF94A3B8;
constexpr std::uint32_t kDim = 0xFF64748B;

constexpr std::uint32_t kPrimary = 0xFF3B82F6;
constexpr std::uint32_t kPrimaryLight = 0xFF60A5FA;
constexpr std::uint32_t kPrimaryBg = 0xFF142645;
constexpr std::uint32_t kPrimaryBorder = 0xFF254B85;

constexpr std::uint32_t kSuccess = 0xFF10B981;
constexpr std::uint32_t kSuccessLight = 0xFF34D399;
constexpr std::uint32_t kSuccessBg = 0xFF0C2D24;
constexpr std::uint32_t kSuccessBorder = 0xFF165947;

constexpr std::uint32_t kWarn = 0xFFF59E0B;
constexpr std::uint32_t kWarnLight = 0xFFFBBF24;
constexpr std::uint32_t kWarnBg = 0xFF33250E;
constexpr std::uint32_t kWarnBorder = 0xFF664715;

constexpr std::uint32_t kDanger = 0xFFEF4444;
constexpr std::uint32_t kDangerLight = 0xFFF87171;
constexpr std::uint32_t kDangerBg = 0xFF361419;
constexpr std::uint32_t kDangerBorder = 0xFF6B212A;

constexpr std::uint32_t kPsBadgeBg = 0xFF1B263B;
constexpr std::uint32_t kPsBadgeBorder = 0xFF334155;
constexpr std::uint32_t kPsCross = 0xFF60A5FA;
constexpr std::uint32_t kPsCircle = 0xFFF87171;
constexpr std::uint32_t kPsTriangle = 0xFF34D399;
constexpr std::uint32_t kPsSquare = 0xFFF472B6;

constexpr std::uint32_t kWhite = 0xFFFFFFFF;
constexpr std::uint32_t kBlack = 0xFF000000;

constexpr const char* kBundledFontPath = "/app0/assets/fonts/ui.ttf";

float clamp01(float v) {
    if (v <= 0.0f) return 0.0f;
    if (v >= 1.0f) return 1.0f;
    return v;
}

std::uint8_t coverage_to_alpha(float cov, std::uint8_t max_alpha) {
    const float clamped = clamp01(cov);
    return static_cast<std::uint8_t>(clamped * static_cast<float>(max_alpha) + 0.5f);
}

std::uint32_t lerp_color(std::uint32_t a, std::uint32_t b, float t) {
    const float c = clamp01(t);
    const auto ar = static_cast<float>((a >> 16) & 0xFFU);
    const auto ag = static_cast<float>((a >> 8) & 0xFFU);
    const auto ab = static_cast<float>(a & 0xFFU);
    const auto br = static_cast<float>((b >> 16) & 0xFFU);
    const auto bg = static_cast<float>((b >> 8) & 0xFFU);
    const auto bb = static_cast<float>(b & 0xFFU);
    const auto r = static_cast<std::uint32_t>(ar + (br - ar) * c + 0.5f);
    const auto g = static_cast<std::uint32_t>(ag + (bg - ag) * c + 0.5f);
    const auto bl = static_cast<std::uint32_t>(ab + (bb - ab) * c + 0.5f);
    return 0xFF000000U | (r << 16) | (g << 8) | bl;
}

int fallback_scale_for_px(int px_size) {
    return std::max(1, (px_size + 4) / 9);
}

bool read_file_bytes(const char* path, std::string& out) {
    out.clear();
    const int fd = ::open(path, O_RDONLY);
    if (fd < 0) {
        return false;
    }
    char buf[16384];
    for (;;) {
        const ssize_t n = ::read(fd, buf, sizeof(buf));
        if (n < 0) {
            ::close(fd);
            out.clear();
            return false;
        }
        if (n == 0) {
            break;
        }
        out.append(buf, static_cast<std::size_t>(n));
    }
    ::close(fd);
    return !out.empty();
}

}  // namespace

FbUi::~FbUi() {
    if (ft_face_ != nullptr) {
        (void)FT_Done_Face(ft_face_);
        ft_face_ = nullptr;
    }
    if (ft_lib_ != nullptr) {
        (void)FT_Done_FreeType(ft_lib_);
        ft_lib_ = nullptr;
    }
    if (video_handle_ >= 0) {
        (void)sceVideoOutClose(video_handle_);
        video_handle_ = -1;
    }
    if (direct_mem_size_ > 0) {
        (void)sceKernelReleaseDirectMemory(direct_mem_off_, direct_mem_size_);
        direct_mem_size_ = 0;
    }
}

bool FbUi::init_font() {
    if (sceSysmoduleLoadModule(ORBIS_SYSMODULE_FREETYPE_OL) < 0) {
        return false;
    }
    if (FT_Init_FreeType(&ft_lib_) != 0) {
        ft_lib_ = nullptr;
        return false;
    }
    // Load TTF into RAM before any sandbox escape so FreeType never depends on /app0 later.
    if (!read_file_bytes(kBundledFontPath, font_bytes_)) {
        (void)FT_Done_FreeType(ft_lib_);
        ft_lib_ = nullptr;
        return false;
    }
    if (FT_New_Memory_Face(ft_lib_, reinterpret_cast<const FT_Byte*>(font_bytes_.data()),
                           static_cast<FT_Long>(font_bytes_.size()), 0, &ft_face_) != 0) {
        ft_face_ = nullptr;
        (void)FT_Done_FreeType(ft_lib_);
        ft_lib_ = nullptr;
        font_bytes_.clear();
        return false;
    }
    ft_ready_ = true;
    current_ft_px_ = 0;
    return true;
}

bool FbUi::set_font_size(int px_size) {
    if (!ft_ready_ || ft_face_ == nullptr) {
        return false;
    }
    const int clamped = std::max(10, std::min(128, px_size));
    if (clamped == current_ft_px_) {
        return true;
    }
    if (FT_Set_Pixel_Sizes(ft_face_, 0, static_cast<FT_UInt>(clamped)) != 0) {
        return false;
    }
    current_ft_px_ = clamped;
    return true;
}

bool FbUi::init() {
    video_handle_ = sceVideoOutOpen(ORBIS_VIDEO_USER_MAIN, ORBIS_VIDEO_OUT_BUS_MAIN, 0, nullptr);
    if (video_handle_ < 0) {
        return false;
    }

    if (sceKernelCreateEqueue(&flip_queue_, "ps4guard_flip") < 0) {
        return false;
    }
    (void)sceVideoOutAddFlipEvent(flip_queue_, video_handle_, nullptr);

    constexpr std::size_t kFbBytes = static_cast<std::size_t>(kWidth) * kHeight * 4U;
    constexpr std::size_t kAlign = 0x200000U;
    constexpr std::size_t kTotal = ((kFbBytes * 2U + kAlign - 1U) / kAlign) * kAlign;
    direct_mem_size_ = kTotal;

    if (sceKernelAllocateDirectMemory(0, sceKernelGetDirectMemorySize(), direct_mem_size_, kAlign,
                                      3, &direct_mem_off_) < 0) {
        direct_mem_size_ = 0;
        return false;
    }

    if (sceKernelMapDirectMemory(&video_mem_, direct_mem_size_, 0x33, 0, direct_mem_off_, kAlign) <
        0) {
        (void)sceKernelReleaseDirectMemory(direct_mem_off_, direct_mem_size_);
        direct_mem_size_ = 0;
        return false;
    }

    frame_buffers_[0] = static_cast<char*>(video_mem_);
    frame_buffers_[1] = static_cast<char*>(video_mem_) + kFbBytes;

    sceVideoOutSetBufferAttribute(&buf_attr_, 0x80000000U, 1, 0, kWidth, kHeight, kWidth);
    if (sceVideoOutRegisterBuffers(video_handle_, 0, reinterpret_cast<void**>(frame_buffers_), 2,
                                   &buf_attr_) != 0) {
        return false;
    }

    (void)sceVideoOutSetFlipRate(video_handle_, 0);
    (void)init_font();
    return true;
}

void FbUi::blend_pixel(int x, int y, std::uint32_t argb, std::uint8_t alpha) {
    if (x < 0 || y < 0 || x >= kWidth || y >= kHeight || alpha == 0) {
        return;
    }
    std::uint32_t* dst = active_pixels() + y * kWidth + x;
    if (alpha == 255) {
        *dst = argb | 0xFF000000U;
        return;
    }
    const std::uint32_t bg = *dst;
    const std::uint32_t inv = 255U - alpha;
    const std::uint32_t r =
        (((argb >> 16) & 0xFFU) * alpha + ((bg >> 16) & 0xFFU) * inv + 127U) / 255U;
    const std::uint32_t g =
        (((argb >> 8) & 0xFFU) * alpha + ((bg >> 8) & 0xFFU) * inv + 127U) / 255U;
    const std::uint32_t b = ((argb & 0xFFU) * alpha + (bg & 0xFFU) * inv + 127U) / 255U;
    *dst = 0xFF000000U | (r << 16) | (g << 8) | b;
}

void FbUi::draw_background() {
    std::uint32_t* px = active_pixels();
    for (int row = 0; row < kHeight; ++row) {
        const float t = static_cast<float>(row) / static_cast<float>(kHeight - 1);
        const std::uint32_t c = lerp_color(kBgTop, kBgBottom, t);
        std::uint32_t* dst = px + row * kWidth;
        for (int col = 0; col < kWidth; ++col) {
            dst[col] = c;
        }
    }
}

void FbUi::fill_rect(int x, int y, int w, int h, std::uint32_t argb) {
    const int x0 = std::max(0, x);
    const int y0 = std::max(0, y);
    const int x1 = std::min(kWidth, x + w);
    const int y1 = std::min(kHeight, y + h);
    if (x0 >= x1 || y0 >= y1) return;

    const std::uint32_t opaque = argb | 0xFF000000U;
    std::uint32_t* px = active_pixels();
    for (int row = y0; row < y1; ++row) {
        std::uint32_t* dst = px + row * kWidth + x0;
        for (int col = x0; col < x1; ++col) {
            *dst++ = opaque;
        }
    }
}

void FbUi::fill_rounded_rect(int x, int y, int w, int h, int radius, std::uint32_t argb) {
    if (w <= 0 || h <= 0) return;
    const int r = std::max(0, std::min(radius, std::min(w / 2, h / 2)));
    if (r == 0) {
        fill_rect(x, y, w, h, argb);
        return;
    }

    // Fast opaque interior spans without corner SDF math.
    fill_rect(x + r, y, w - 2 * r, h, argb);
    fill_rect(x, y + r, r, h - 2 * r, argb);
    fill_rect(x + w - r, y + r, r, h - 2 * r, argb);

    const float rf = static_cast<float>(r);
    const float cx_l = static_cast<float>(x + r) - 0.5f;
    const float cx_r = static_cast<float>(x + w - r) - 0.5f;
    const float cy_t = static_cast<float>(y + r) - 0.5f;
    const float cy_b = static_cast<float>(y + h - r) - 0.5f;

    auto paint_corner = [&](int bx, int by, float cx, float cy) {
        for (int py = by; py < by + r; ++py) {
            const float dy = static_cast<float>(py) - cy;
            for (int px = bx; px < bx + r; ++px) {
                const float dx = static_cast<float>(px) - cx;
                const float d = std::hypotf(dx, dy) - rf;
                const std::uint8_t a = coverage_to_alpha(0.5f - d, 255);
                if (a > 0) {
                    blend_pixel(px, py, argb, a);
                }
            }
        }
    };

    paint_corner(x, y, cx_l, cy_t);
    paint_corner(x + w - r, y, cx_r, cy_t);
    paint_corner(x, y + h - r, cx_l, cy_b);
    paint_corner(x + w - r, y + h - r, cx_r, cy_b);
}

void FbUi::draw_rounded_border(int x, int y, int w, int h, int radius, float thickness,
                               std::uint32_t argb) {
    if (w <= 0 || h <= 0 || thickness <= 0.0f) return;
    const int r = std::max(0, std::min(radius, std::min(w / 2, h / 2)));
    const int t_int = std::max(1, static_cast<int>(std::roundf(thickness)));

    // Straight border segments.
    fill_rect(x + r, y, w - 2 * r, t_int, argb);
    fill_rect(x + r, y + h - t_int, w - 2 * r, t_int, argb);
    fill_rect(x, y + r, t_int, h - 2 * r, argb);
    fill_rect(x + w - t_int, y + r, t_int, h - 2 * r, argb);

    if (r == 0) return;

    const float r_out = static_cast<float>(r);
    const float r_in = std::max(0.0f, r_out - thickness);
    const float cx_l = static_cast<float>(x + r) - 0.5f;
    const float cx_r = static_cast<float>(x + w - r) - 0.5f;
    const float cy_t = static_cast<float>(y + r) - 0.5f;
    const float cy_b = static_cast<float>(y + h - r) - 0.5f;

    auto paint_arc = [&](int bx, int by, float cx, float cy) {
        for (int py = by; py < by + r; ++py) {
            const float dy = static_cast<float>(py) - cy;
            for (int px = bx; px < bx + r; ++px) {
                const float dx = static_cast<float>(px) - cx;
                const float dist = std::hypotf(dx, dy);
                const float outer_cov = clamp01(0.5f - (dist - r_out));
                const float inner_cov = clamp01(0.5f - (r_in - dist));
                const std::uint8_t a = coverage_to_alpha(outer_cov * inner_cov, 255);
                if (a > 0) {
                    blend_pixel(px, py, argb, a);
                }
            }
        }
    };

    paint_arc(x, y, cx_l, cy_t);
    paint_arc(x + w - r, y, cx_r, cy_t);
    paint_arc(x, y + h - r, cx_l, cy_b);
    paint_arc(x + w - r, y + h - r, cx_r, cy_b);
}

void FbUi::draw_circle_aa(float cx, float cy, float radius, std::uint32_t argb,
                          std::uint8_t max_alpha) {
    const int x0 = std::max(0, static_cast<int>(std::floorf(cx - radius - 2.0f)));
    const int x1 = std::min(kWidth - 1, static_cast<int>(std::ceilf(cx + radius + 2.0f)));
    const int y0 = std::max(0, static_cast<int>(std::floorf(cy - radius - 2.0f)));
    const int y1 = std::min(kHeight - 1, static_cast<int>(std::ceilf(cy + radius + 2.0f)));
    for (int py = y0; py <= y1; ++py) {
        const float dy = static_cast<float>(py) - cy;
        for (int px = x0; px <= x1; ++px) {
            const float dx = static_cast<float>(px) - cx;
            const float d = std::hypotf(dx, dy) - radius;
            const std::uint8_t a = coverage_to_alpha(0.5f - d, max_alpha);
            if (a > 0) {
                blend_pixel(px, py, argb, a);
            }
        }
    }
}

void FbUi::draw_ring_aa(float cx, float cy, float radius, float thickness, std::uint32_t argb,
                        std::uint8_t max_alpha) {
    const float half_t = thickness * 0.5f;
    const float outer = radius + half_t;
    const int x0 = std::max(0, static_cast<int>(std::floorf(cx - outer - 2.0f)));
    const int x1 = std::min(kWidth - 1, static_cast<int>(std::ceilf(cx + outer + 2.0f)));
    const int y0 = std::max(0, static_cast<int>(std::floorf(cy - outer - 2.0f)));
    const int y1 = std::min(kHeight - 1, static_cast<int>(std::ceilf(cy + outer + 2.0f)));
    for (int py = y0; py <= y1; ++py) {
        const float dy = static_cast<float>(py) - cy;
        for (int px = x0; px <= x1; ++px) {
            const float dx = static_cast<float>(px) - cx;
            const float d = std::fabsf(std::hypotf(dx, dy) - radius) - half_t;
            const std::uint8_t a = coverage_to_alpha(0.5f - d, max_alpha);
            if (a > 0) {
                blend_pixel(px, py, argb, a);
            }
        }
    }
}

void FbUi::draw_line_aa(float x0, float y0, float x1, float y1, float half_width,
                        std::uint32_t argb, std::uint8_t max_alpha) {
    const float pad = half_width + 2.0f;
    const int bx0 = std::max(0, static_cast<int>(std::floorf(std::min(x0, x1) - pad)));
    const int bx1 = std::min(kWidth - 1, static_cast<int>(std::ceilf(std::max(x0, x1) + pad)));
    const int by0 = std::max(0, static_cast<int>(std::floorf(std::min(y0, y1) - pad)));
    const int by1 = std::min(kHeight - 1, static_cast<int>(std::ceilf(std::max(y0, y1) + pad)));

    const float vx = x1 - x0;
    const float vy = y1 - y0;
    const float len2 = vx * vx + vy * vy;

    for (int py = by0; py <= by1; ++py) {
        const float p_y = static_cast<float>(py);
        for (int px = bx0; px <= bx1; ++px) {
            const float p_x = static_cast<float>(px);
            float t = 0.0f;
            if (len2 > 1e-5f) {
                t = clamp01(((p_x - x0) * vx + (p_y - y0) * vy) / len2);
            }
            const float dx = p_x - (x0 + t * vx);
            const float dy = p_y - (y0 + t * vy);
            const float d = std::hypotf(dx, dy) - half_width;
            const std::uint8_t a = coverage_to_alpha(0.5f - d, max_alpha);
            if (a > 0) {
                blend_pixel(px, py, argb, a);
            }
        }
    }
}

void FbUi::draw_ps_button(int cx, int cy, int radius, PsButton btn) {
    const auto fcx = static_cast<float>(cx);
    const auto fcy = static_cast<float>(cy);
    const auto r = static_cast<float>(radius);

    draw_circle_aa(fcx, fcy, r, kPsBadgeBg);
    draw_ring_aa(fcx, fcy, r - 0.75f, 1.5f, kPsBadgeBorder);

    const float stroke = std::max(1.35f, r * 0.095f);
    switch (btn) {
        case PsButton::Cross: {
            const float d = r * 0.40f;
            draw_line_aa(fcx - d, fcy - d, fcx + d, fcy + d, stroke, kPsCross);
            draw_line_aa(fcx + d, fcy - d, fcx - d, fcy + d, stroke, kPsCross);
            break;
        }
        case PsButton::Circle: {
            draw_ring_aa(fcx, fcy, r * 0.44f, stroke * 2.0f, kPsCircle);
            break;
        }
        case PsButton::Triangle: {
            const float top_y = fcy - r * 0.45f;
            const float bot_y = fcy + r * 0.35f;
            const float half_w = r * 0.47f;
            draw_line_aa(fcx, top_y, fcx + half_w, bot_y, stroke, kPsTriangle);
            draw_line_aa(fcx + half_w, bot_y, fcx - half_w, bot_y, stroke, kPsTriangle);
            draw_line_aa(fcx - half_w, bot_y, fcx, top_y, stroke, kPsTriangle);
            break;
        }
        case PsButton::Square: {
            const float d = r * 0.38f;
            draw_line_aa(fcx - d, fcy - d, fcx + d, fcy - d, stroke, kPsSquare);
            draw_line_aa(fcx + d, fcy - d, fcx + d, fcy + d, stroke, kPsSquare);
            draw_line_aa(fcx + d, fcy + d, fcx - d, fcy + d, stroke, kPsSquare);
            draw_line_aa(fcx - d, fcy + d, fcx - d, fcy - d, stroke, kPsSquare);
            break;
        }
    }
}

void FbUi::draw_status_icon(int cx, int cy, int radius, StatusKind kind) {
    const auto fcx = static_cast<float>(cx);
    const auto fcy = static_cast<float>(cy);
    const auto r = static_cast<float>(radius);

    if (kind == StatusKind::Ok) {
        draw_circle_aa(fcx, fcy, r + 4.0f, kSuccess, 42);
        draw_circle_aa(fcx, fcy, r, kSuccessBg);
        draw_ring_aa(fcx, fcy, r - 0.75f, 1.8f, kSuccess);
        const float sw = std::max(1.25f, r * 0.12f);
        draw_line_aa(fcx - r * 0.38f, fcy + r * 0.04f, fcx - r * 0.08f, fcy + r * 0.34f, sw,
                     kSuccessLight);
        draw_line_aa(fcx - r * 0.08f, fcy + r * 0.34f, fcx + r * 0.42f, fcy - r * 0.28f, sw,
                     kSuccessLight);
    } else if (kind == StatusKind::Warn) {
        draw_circle_aa(fcx, fcy, r + 4.0f, kWarn, 36);
        const float top_y = fcy - r * 0.85f;
        const float bot_y = fcy + r * 0.72f;
        const float hw = r * 0.88f;
        const float sw = std::max(1.25f, r * 0.12f);
        draw_line_aa(fcx, top_y, fcx + hw, bot_y, sw, kWarn);
        draw_line_aa(fcx + hw, bot_y, fcx - hw, bot_y, sw, kWarn);
        draw_line_aa(fcx - hw, bot_y, fcx, top_y, sw, kWarn);
        draw_line_aa(fcx, fcy - r * 0.28f, fcx, fcy + r * 0.16f, sw, kWarnLight);
        draw_circle_aa(fcx, fcy + r * 0.44f, sw * 1.05f, kWarnLight);
    } else if (kind == StatusKind::Error) {
        draw_circle_aa(fcx, fcy, r + 4.0f, kDanger, 40);
        draw_circle_aa(fcx, fcy, r, kDangerBg);
        draw_ring_aa(fcx, fcy, r - 0.75f, 1.8f, kDanger);
        const float d = r * 0.34f;
        const float sw = std::max(1.25f, r * 0.12f);
        draw_line_aa(fcx - d, fcy - d, fcx + d, fcy + d, sw, kDangerLight);
        draw_line_aa(fcx + d, fcy - d, fcx - d, fcy + d, sw, kDangerLight);
    } else {
        draw_circle_aa(fcx, fcy, r + 4.0f, kPrimary, 40);
        draw_circle_aa(fcx, fcy, r, kPrimaryBg);
        draw_ring_aa(fcx, fcy, r - 0.75f, 1.8f, kPrimary);
        const float sw = std::max(1.25f, r * 0.12f);
        draw_circle_aa(fcx, fcy - r * 0.34f, sw * 1.1f, kPrimaryLight);
        draw_line_aa(fcx, fcy - r * 0.04f, fcx, fcy + r * 0.42f, sw, kPrimaryLight);
    }
}

void FbUi::draw_shield_icon(int cx, int cy, int height) {
    const float h = static_cast<float>(height);
    const float w = h * 0.86f;
    const float half_h = h * 0.5f;
    const float half_w = w * 0.5f;
    const int x0 = std::max(0, static_cast<int>(std::floorf(cx - half_w - 3.0f)));
    const int x1 = std::min(kWidth - 1, static_cast<int>(std::ceilf(cx + half_w + 3.0f)));
    const int y0 = std::max(0, static_cast<int>(std::floorf(cy - half_h - 3.0f)));
    const int y1 = std::min(kHeight - 1, static_cast<int>(std::ceilf(cy + half_h + 3.0f)));

    for (int py = y0; py <= y1; ++py) {
        const float ny = (static_cast<float>(py) - static_cast<float>(cy)) / half_h;  // -1..1
        if (ny < -1.08f || ny > 1.08f) continue;

        // Slight top arch and smooth lower shield taper.
        const float top_cut = -0.82f - 0.18f * (1.0f - std::min(1.0f, std::fabsf(0.0f)));
        (void)top_cut;
        float max_nx = 1.0f;
        if (ny > -0.10f) {
            const float u = (ny + 0.10f) / 1.10f;
            max_nx = std::max(0.0f, 1.0f - u * u);
        }
        const std::uint32_t fill_col = lerp_color(0xFF2563EB, 0xFF1D4ED8, (ny + 1.0f) * 0.5f);

        for (int px = x0; px <= x1; ++px) {
            const float nx = std::fabsf(static_cast<float>(px) - static_cast<float>(cx)) / half_w;
            const float top_edge = -0.96f + 0.14f * nx * nx;
            const float d_top = (top_edge - ny) * half_h;
            const float d_side = (nx - max_nx) * half_w;
            const float d_bot = (ny - 1.0f) * half_h;
            const float d = std::max(d_top, std::max(d_side, d_bot));
            const std::uint8_t a = coverage_to_alpha(0.5f - d, 255);
            if (a > 0) {
                const bool rim = d > -2.2f;
                blend_pixel(px, py, rim ? kPrimaryLight : fill_col, a);
            }
        }
    }

    const float sw = std::max(1.5f, h * 0.055f);
    draw_line_aa(static_cast<float>(cx) - w * 0.22f, static_cast<float>(cy) + h * 0.02f,
                 static_cast<float>(cx) - w * 0.04f, static_cast<float>(cy) + h * 0.20f, sw,
                 kWhite);
    draw_line_aa(static_cast<float>(cx) - w * 0.04f, static_cast<float>(cy) + h * 0.20f,
                 static_cast<float>(cx) + w * 0.25f, static_cast<float>(cy) - h * 0.16f, sw,
                 kWhite);
}

int FbUi::measure_text_width(const std::string& text, int px_size, bool bold) {
    if (text.empty()) return 0;
    if (!ft_ready_ || !set_font_size(px_size)) {
        const int scale = fallback_scale_for_px(px_size);
        return static_cast<int>(text.size()) * 8 * scale;
    }

    int width = 0;
    FT_UInt prev_glyph = 0;
    const bool use_kerning = FT_HAS_KERNING(ft_face_) != 0;

    for (unsigned char ch : text) {
        if (ch < 0x20 || ch > 0x7E) {
            ch = '?';
        }
        const FT_UInt glyph_index = FT_Get_Char_Index(ft_face_, ch);
        if (use_kerning && prev_glyph != 0 && glyph_index != 0) {
            FT_Vector kern{};
            if (FT_Get_Kerning(ft_face_, prev_glyph, glyph_index, FT_KERNING_DEFAULT, &kern) == 0) {
                width += static_cast<int>(kern.x >> 6);
            }
        }
        if (FT_Load_Glyph(ft_face_, glyph_index, FT_LOAD_DEFAULT) == 0) {
            width += static_cast<int>(ft_face_->glyph->advance.x >> 6);
        }
        prev_glyph = glyph_index;
    }
    if (bold) {
        width += 1;
    }
    return width;
}

void FbUi::draw_text_baseline(int x, int baseline_y, const std::string& text, int px_size,
                              std::uint32_t argb, bool bold) {
    if (text.empty()) return;

    if (!ft_ready_ || !set_font_size(px_size)) {
        const int scale = fallback_scale_for_px(px_size);
        const int top_y = baseline_y - 7 * scale;
        int cx = x;
        for (unsigned char ch : text) {
            if (ch < 0x20 || ch > 0x7E) {
                ch = '?';
            }
            const std::uint8_t* glyph = kFont8x8[ch - 0x20];
            for (int r = 0; r < 8; ++r) {
                const std::uint8_t bits = glyph[r];
                for (int c = 0; c < 8; ++c) {
                    if ((bits >> c) & 1U) {
                        fill_rect(cx + c * scale, top_y + r * scale, scale, scale, argb);
                    }
                }
            }
            cx += 8 * scale;
        }
        return;
    }

    int pen_x = x;
    FT_UInt prev_glyph = 0;
    const bool use_kerning = FT_HAS_KERNING(ft_face_) != 0;
    FT_GlyphSlot slot = ft_face_->glyph;

    for (unsigned char ch : text) {
        if (ch < 0x20 || ch > 0x7E) {
            ch = '?';
        }
        const FT_UInt glyph_index = FT_Get_Char_Index(ft_face_, ch);
        if (use_kerning && prev_glyph != 0 && glyph_index != 0) {
            FT_Vector kern{};
            if (FT_Get_Kerning(ft_face_, prev_glyph, glyph_index, FT_KERNING_DEFAULT, &kern) == 0) {
                pen_x += static_cast<int>(kern.x >> 6);
            }
        }
        if (FT_Load_Glyph(ft_face_, glyph_index, FT_LOAD_DEFAULT) != 0) {
            prev_glyph = glyph_index;
            continue;
        }
        if (FT_Render_Glyph(slot, FT_RENDER_MODE_NORMAL) != 0) {
            prev_glyph = glyph_index;
            continue;
        }

        const int bw = static_cast<int>(slot->bitmap.width);
        const int bh = static_cast<int>(slot->bitmap.rows);
        const int pitch = slot->bitmap.pitch;
        const int gx = pen_x + slot->bitmap_left;
        const int gy = baseline_y - slot->bitmap_top;

        for (int row = 0; row < bh; ++row) {
            const std::uint8_t* src =
                reinterpret_cast<const std::uint8_t*>(slot->bitmap.buffer) + row * pitch;
            for (int col = 0; col < bw; ++col) {
                const std::uint8_t a = src[col];
                if (a > 0) {
                    blend_pixel(gx + col, gy + row, argb, a);
                    if (bold) {
                        blend_pixel(gx + col + 1, gy + row, argb, static_cast<std::uint8_t>(a / 2));
                    }
                }
            }
        }

        pen_x += static_cast<int>(slot->advance.x >> 6);
        prev_glyph = glyph_index;
    }
}

void FbUi::draw_text(int x, int y, const std::string& text, int px_size, std::uint32_t argb,
                     bool bold) {
    const int baseline_y = y + (px_size * 4) / 5;
    draw_text_baseline(x, baseline_y, text, px_size, argb, bold);
}

void FbUi::draw_text_vcentered(int x, int cy, const std::string& text, int px_size,
                               std::uint32_t argb, bool bold) {
    const int baseline_y = cy + static_cast<int>(px_size * 0.36f);
    draw_text_baseline(x, baseline_y, text, px_size, argb, bold);
}

void FbUi::draw_text_centered(int cx, int y, const std::string& text, int px_size,
                              std::uint32_t argb, bool bold) {
    const int tw = measure_text_width(text, px_size, bold);
    draw_text(cx - tw / 2, y, text, px_size, argb, bold);
}

void FbUi::draw_text_centered_v(int cx, int cy, const std::string& text, int px_size,
                                std::uint32_t argb, bool bold) {
    const int tw = measure_text_width(text, px_size, bold);
    draw_text_vcentered(cx - tw / 2, cy, text, px_size, argb, bold);
}

std::vector<std::string> FbUi::wrap_text(const std::string& text, int px_size, int max_width,
                                         int max_lines, bool bold) {
    std::vector<std::string> lines;
    if (text.empty() || max_lines <= 0) return lines;

    std::string current;
    std::size_t pos = 0;
    while (pos < text.size()) {
        while (pos < text.size() && text[pos] == ' ') {
            ++pos;
        }
        if (pos >= text.size()) break;

        std::size_t next_space = text.find(' ', pos);
        if (next_space == std::string::npos) {
            next_space = text.size();
        }
        std::string word = text.substr(pos, next_space - pos);
        pos = next_space;

        // Hard-split any single token wider than max_width (such as a long path).
        while (!word.empty() && measure_text_width(word, px_size, bold) > max_width) {
            if (!current.empty()) {
                lines.push_back(current);
                current.clear();
                if (static_cast<int>(lines.size()) >= max_lines) return lines;
            }
            std::size_t cut = word.size();
            while (cut > 1 && measure_text_width(word.substr(0, cut), px_size, bold) > max_width) {
                --cut;
            }
            lines.push_back(word.substr(0, cut));
            word.erase(0, cut);
            if (static_cast<int>(lines.size()) >= max_lines) return lines;
        }
        if (word.empty()) continue;

        const std::string candidate = current.empty() ? word : (current + " " + word);
        if (measure_text_width(candidate, px_size, bold) <= max_width) {
            current = candidate;
        } else {
            if (!current.empty()) {
                lines.push_back(current);
                if (static_cast<int>(lines.size()) >= max_lines) return lines;
            }
            current = word;
        }
    }

    if (!current.empty() && static_cast<int>(lines.size()) < max_lines) {
        lines.push_back(current);
    }
    return lines;
}

int FbUi::draw_pill(int x, int cy, const std::string& text, int px_size, std::uint32_t bg,
                    std::uint32_t border, std::uint32_t fg, bool bold) {
    const int tw = measure_text_width(text, px_size, bold);
    const int pad_x = 18;
    const int h = px_size + 16;
    const int w = tw + pad_x * 2;
    const int y = cy - h / 2;
    fill_rounded_rect(x, y, w, h, h / 2, bg);
    draw_rounded_border(x, y, w, h, h / 2, 1.5f, border);
    draw_text_vcentered(x + pad_x, cy, text, px_size, fg, bold);
    return w;
}

int FbUi::draw_button_legend(int x, int cy, PsButton btn, const std::string& label, int px_size,
                             std::uint32_t fg) {
    const int r = 18;
    draw_ps_button(x + r, cy, r, btn);
    const int text_x = x + r * 2 + 12;
    draw_text_vcentered(text_x, cy, label, px_size, fg, false);
    return r * 2 + 12 + measure_text_width(label, px_size, false);
}

void FbUi::draw_qr_code(int cx, int y, int frame_size, const std::string& url) {
    std::uint8_t qr[qrcodegen_BUFFER_LEN_MAX];
    std::uint8_t tmp[qrcodegen_BUFFER_LEN_MAX];
    if (!qrcodegen_encodeText(url.c_str(), tmp, qr, qrcodegen_Ecc_MEDIUM, qrcodegen_VERSION_MIN,
                              qrcodegen_VERSION_MAX, qrcodegen_Mask_AUTO, true)) {
        return;
    }

    const int fx = cx - frame_size / 2;
    fill_rounded_rect(fx, y, frame_size, frame_size, 22, kWhite);
    draw_rounded_border(fx, y, frame_size, frame_size, 22, 2.0f, 0xFFCBD5E1);

    const int inner_pad = 22;
    const int inner_box = frame_size - inner_pad * 2;
    const int modules = qrcodegen_getSize(qr);
    const int cell_px = std::max(2, inner_box / modules);
    const int actual_px = cell_px * modules;
    const int ox = cx - actual_px / 2;
    const int oy = y + (frame_size - actual_px) / 2;

    for (int my = 0; my < modules; ++my) {
        for (int mx = 0; mx < modules; ++mx) {
            if (qrcodegen_getModule(qr, mx, my)) {
                fill_rect(ox + mx * cell_px, oy + my * cell_px, cell_px, cell_px, kBlack);
            }
        }
    }
}

void FbUi::present() {
    const std::int64_t fid = frame_id_++;
    (void)sceVideoOutSubmitFlip(video_handle_, active_idx_, ORBIS_VIDEO_OUT_FLIP_VSYNC, fid);

    for (;;) {
        OrbisVideoOutFlipStatus fs{};
        (void)sceVideoOutGetFlipStatus(video_handle_, &fs);
        if (fs.flipArg >= fid) {
            break;
        }
        OrbisKernelEvent ev{};
        int cnt = 0;
        if (sceKernelWaitEqueue(flip_queue_, &ev, 1, &cnt, nullptr) != 0) {
            break;
        }
    }
    active_idx_ = (active_idx_ + 1) % 2;
}

void FbUi::render(const CompanionStatus& st,
                  UiScreen screen,
                  const std::string& banner_msg,
                  bool banner_is_error,
                  bool busy) {
    draw_background();

    // Top Header Bar
    fill_rect(0, 0, kWidth, 102, kBarBg);
    fill_rect(0, 102, kWidth, 1, kBorder);

    const int header_cy = 51;
    draw_shield_icon(92, header_cy, 46);
    const int title_x = 128;
    const std::string title = "PS4Guard";
    draw_text_vcentered(title_x, header_cy, title, 36, kText, true);

    const int version_x = title_x + measure_text_width(title, 36, true) + 18;
    const std::string ver_label = "v" + st.bundled_version;
    const int ver_w = draw_pill(version_x, header_cy, ver_label, 18, kPrimaryBg, kPrimaryBorder,
                                kPrimaryLight, true);
    draw_text_vcentered(version_x + ver_w + 18, header_cy, "Companion Setup", 20, kMuted, false);

    // Right-aligned network badge (measured dynamically)
    const bool has_ip = !st.lan_ip.empty();
    const std::string net_text = has_ip ? ("LAN  " + st.lan_ip) : "No Network";
    const int net_tw = measure_text_width(net_text, 19, true);
    const int net_w = 18 + 14 + 12 + net_tw + 20;
    const int net_h = 40;
    const int net_x = kWidth - 72 - net_w;
    const int net_y = header_cy - net_h / 2;
    fill_rounded_rect(net_x, net_y, net_w, net_h, net_h / 2, kRowBg);
    draw_rounded_border(net_x, net_y, net_w, net_h, net_h / 2, 1.5f, kBorder);
    draw_circle_aa(static_cast<float>(net_x + 22), static_cast<float>(header_cy), 8.0f,
                   has_ip ? kSuccess : kWarn, 55);
    draw_circle_aa(static_cast<float>(net_x + 22), static_cast<float>(header_cy), 5.0f,
                   has_ip ? kSuccessLight : kWarnLight);
    draw_text_vcentered(net_x + 38, header_cy, net_text, 19, has_ip ? kTextSoft : kWarnLight, true);

    // Modal 1: Admin Account Required
    if (st.admin_blocked) {
        const int cx = kWidth / 2;
        const int mw = 1040;
        const int mh = 430;
        const int mx = cx - mw / 2;
        const int my = 310;
        fill_rounded_rect(mx, my, mw, mh, 22, kCardBg);
        draw_rounded_border(mx, my, mw, mh, 22, 2.0f, kDangerBorder);
        draw_status_icon(cx, my + 82, 26, StatusKind::Error);
        draw_text_centered(cx, my + 132, "Admin Account Required", 34, kDangerLight, true);
        draw_text_centered(cx, my + 198, "This PS4 profile is not listed as a PS4Guard Admin.", 22,
                           kText, false);
        draw_text_centered(cx, my + 240,
                           "Switch to an Admin profile to install, update, or uninstall.", 20,
                           kMuted, false);

        const std::string exit_lbl = "Exit Companion";
        const int total_w = 36 + 12 + measure_text_width(exit_lbl, 22, false);
        (void)draw_button_legend(cx - total_w / 2, my + 350, PsButton::Circle, exit_lbl, 22,
                                 kTextSoft);
        present();
        return;
    }

    // Modal 2: Confirm Full Uninstall
    if (screen == UiScreen::ConfirmUninstall) {
        const int cx = kWidth / 2;
        const int mw = 1080;
        const int mh = 540;
        const int mx = cx - mw / 2;
        const int my = 250;
        fill_rounded_rect(mx, my, mw, mh, 22, kCardBg);
        draw_rounded_border(mx, my, mw, mh, 22, 2.0f, kDangerBorder);
        draw_status_icon(cx, my + 74, 26, StatusKind::Warn);
        draw_text_centered(cx, my + 122, "Confirm Full Uninstall", 34, kDangerLight, true);

        const int bx = mx + 120;
        int by = my + 196;
        const char* bullets[] = {
            "Stop all running PS4Guard background processes cleanly",
            "Restore web browser access for all managed accounts",
            "Remove only PS4Guard from payloads.ini and plugins.ini",
            "Delete /data/ps4guard/, AutoRun ELF, and boot plugin"
        };
        for (const char* line : bullets) {
            draw_circle_aa(static_cast<float>(bx), static_cast<float>(by + 11), 4.0f, kDangerLight);
            draw_text(bx + 20, by, line, 21, kTextSoft, false);
            by += 44;
        }

        const std::string confirm_lbl = "Confirm Uninstall";
        const std::string cancel_lbl = "Cancel";
        const int w1 = 36 + 12 + measure_text_width(confirm_lbl, 22, false);
        const int w2 = 36 + 12 + measure_text_width(cancel_lbl, 22, false);
        const int gap = 72;
        const int start_x = cx - (w1 + gap + w2) / 2;
        (void)draw_button_legend(start_x, my + 458, PsButton::Cross, confirm_lbl, 22, kDangerLight);
        (void)draw_button_legend(start_x + w1 + gap, my + 458, PsButton::Circle, cancel_lbl, 22,
                                 kTextSoft);
        present();
        return;
    }

    // Modal 3: Uninstall Complete
    if (screen == UiScreen::UninstallDone) {
        const int cx = kWidth / 2;
        const int mw = 1080;
        const int mh = 450;
        const int mx = cx - mw / 2;
        const int my = 300;
        fill_rounded_rect(mx, my, mw, mh, 22, kCardBg);
        draw_rounded_border(mx, my, mw, mh, 22, 2.0f, kSuccessBorder);
        draw_status_icon(cx, my + 82, 26, StatusKind::Ok);
        draw_text_centered(cx, my + 134, "Uninstall Complete", 34, kSuccessLight, true);
        draw_text_centered(cx, my + 200,
                           "All PS4Guard service files and auto-start entries have been removed.",
                           21, kText, false);
        draw_text_centered(cx, my + 244,
                           "You can now delete the PS4Guard app from the PS4 Home Screen.", 20,
                           kWarnLight, false);

        const std::string exit_lbl = "Exit Companion";
        const int total_w = 36 + 12 + measure_text_width(exit_lbl, 22, false);
        (void)draw_button_legend(cx - total_w / 2, my + 364, PsButton::Circle, exit_lbl, 22,
                                 kTextSoft);
        present();
        return;
    }

    // Main 2-Column Dashboard
    const int lx = 72;
    const int ly = 136;
    const int lw = 1020;

    // Left Card 1: System Status
    const int status_h = 500;
    fill_rounded_rect(lx, ly, lw, status_h, 20, kCardBg);
    draw_rounded_border(lx, ly, lw, status_h, 20, 1.5f, kBorder);

    fill_rounded_rect(lx + 30, ly + 28, 5, 28, 2, kPrimary);
    draw_text_vcentered(lx + 48, ly + 42, "System Status", 26, kText, true);

    const bool all_ready = st.service_running && !st.needs_install_or_update() &&
                           st.plugin_loader_enabled && st.binloader_enabled &&
                           !st.usb_kill_switch_active;
    {
        const std::string sum_lbl =
            all_ready ? "All Systems Ready"
                      : (st.has_partial_or_full_install() ? "Attention Needed" : "Ready to Install");
        const std::uint32_t sum_bg = all_ready ? kSuccessBg : kPrimaryBg;
        const std::uint32_t sum_bd = all_ready ? kSuccessBorder : kPrimaryBorder;
        const std::uint32_t sum_fg = all_ready ? kSuccessLight : kPrimaryLight;
        const int sum_w = measure_text_width(sum_lbl, 17, true) + 36;
        (void)draw_pill(lx + lw - 30 - sum_w, ly + 42, sum_lbl, 17, sum_bg, sum_bd, sum_fg, true);
    }

    fill_rect(lx + 30, ly + 78, lw - 60, 1, kBorderSubtle);

    int ry = ly + 96;
    auto draw_status_row = [&](const std::string& label, const std::string& sub, StatusKind kind,
                               const std::string& badge_text, std::uint32_t b_bg,
                               std::uint32_t b_bd, std::uint32_t b_fg) {
        const int row_x = lx + 30;
        const int row_w = lw - 60;
        const int row_h = 66;
        const int row_cy = ry + row_h / 2;

        fill_rounded_rect(row_x, ry, row_w, row_h, 13, kRowBg);
        draw_rounded_border(row_x, ry, row_w, row_h, 13, 1.0f, kBorderSubtle);
        draw_status_icon(row_x + 30, row_cy, 12, kind);

        const int lbl_x = row_x + 58;
        draw_text_vcentered(lbl_x, row_cy, label, 21, kText, false);
        if (!sub.empty()) {
            const int sub_x = lbl_x + measure_text_width(label, 21, false) + 14;
            draw_text_vcentered(sub_x, row_cy, sub, 17, kDim, false);
        }

        const int pill_w = measure_text_width(badge_text, 17, true) + 36;
        (void)draw_pill(row_x + row_w - 16 - pill_w, row_cy, badge_text, 17, b_bg, b_bd, b_fg,
                        true);
        ry += 78;
    };

    const std::string svc_val =
        st.service_running
            ? (st.live_daemon_version.empty() ? "Running" : ("Running v" + st.live_daemon_version))
            : "Stopped";
    draw_status_row("Background Service", "Port 8844",
                    st.service_running ? StatusKind::Ok : StatusKind::Error, svc_val,
                    st.service_running ? kSuccessBg : kDangerBg,
                    st.service_running ? kSuccessBorder : kDangerBorder,
                    st.service_running ? kSuccessLight : kDangerLight);

    std::string files_val = "Not Installed";
    StatusKind files_kind = StatusKind::Warn;
    std::uint32_t files_bg = kWarnBg;
    std::uint32_t files_bd = kWarnBorder;
    std::uint32_t files_fg = kWarnLight;
    if (st.daemon_files_installed && st.installed_version == st.bundled_version) {
        files_val = "Installed v" + st.installed_version;
        files_kind = StatusKind::Ok;
        files_bg = kSuccessBg;
        files_bd = kSuccessBorder;
        files_fg = kSuccessLight;
    } else if (st.daemon_files_installed || st.daemon_elf_exists || st.www_installed) {
        files_val = "Update Available";
        files_kind = StatusKind::Warn;
        files_bg = kWarnBg;
        files_bd = kWarnBorder;
        files_fg = kWarnLight;
    }
    draw_status_row("Daemon & Web Files", "/data/ps4guard", files_kind, files_val, files_bg,
                    files_bd, files_fg);

    const bool auto_ok = st.is_autorun_configured();
    const bool auto_partial = st.autorun_payload_installed || st.autorun_enabled_in_ini ||
                              st.plugin_installed || st.plugin_enabled_in_ini;
    draw_status_row("GoldHEN Boot Auto-Start", "payloads.ini + PRX",
                    auto_ok ? StatusKind::Ok : StatusKind::Warn,
                    auto_ok ? "Configured" : (auto_partial ? "Update Needed" : "Not Configured"),
                    auto_ok ? kSuccessBg : kWarnBg, auto_ok ? kSuccessBorder : kWarnBorder,
                    auto_ok ? kSuccessLight : kWarnLight);

    draw_status_row("GoldHEN Plugin Loader", "",
                    st.plugin_loader_enabled ? StatusKind::Ok : StatusKind::Error,
                    st.plugin_loader_enabled ? "Enabled" : "Disabled",
                    st.plugin_loader_enabled ? kSuccessBg : kDangerBg,
                    st.plugin_loader_enabled ? kSuccessBorder : kDangerBorder,
                    st.plugin_loader_enabled ? kSuccessLight : kDangerLight);

    draw_status_row("GoldHEN BinLoader", "Port 9090",
                    st.binloader_enabled ? StatusKind::Ok : StatusKind::Error,
                    st.binloader_enabled ? "Enabled" : "Disabled",
                    st.binloader_enabled ? kSuccessBg : kDangerBg,
                    st.binloader_enabled ? kSuccessBorder : kDangerBorder,
                    st.binloader_enabled ? kSuccessLight : kDangerLight);

    // Left Card 2: Smart Guidance / Live Feedback Card
    const int info_y = ly + status_h + 24;
    const int info_h = 276;
    auto draw_feedback_card = [&](StatusKind kind, std::uint32_t bg, std::uint32_t bd,
                                  std::uint32_t title_col, const std::string& heading,
                                  const std::vector<std::string>& body_lines,
                                  const std::string& footer_note) {
        fill_rounded_rect(lx, info_y, lw, info_h, 20, bg);
        draw_rounded_border(lx, info_y, lw, info_h, 20, 1.5f, bd);
        draw_status_icon(lx + 46, info_y + 48, 15, kind);
        draw_text_vcentered(lx + 76, info_y + 48, heading, 24, title_col, true);

        int ty = info_y + 88;
        for (const auto& ln : body_lines) {
            draw_text(lx + 36, ty, ln, 20, kTextSoft, false);
            ty += 34;
        }
        if (!footer_note.empty()) {
            draw_text(lx + 36, info_y + info_h - 46, footer_note, 17, kMuted, false);
        }
    };

    const int wrap_w = lw - 72;
    if (busy) {
        const auto lines = wrap_text(banner_msg.empty() ? "Please wait..." : banner_msg, 20, wrap_w,
                                     3, false);
        draw_feedback_card(StatusKind::Info, kCardBg, kPrimaryBorder, kPrimaryLight, "Working...",
                           lines, "Do not close the application while files are being updated.");
    } else if (!banner_msg.empty() && banner_is_error) {
        const auto lines = wrap_text(banner_msg, 20, wrap_w, 3, false);
        draw_feedback_card(StatusKind::Error, kDangerBg, kDangerBorder, kDangerLight,
                           "Action Failed", lines,
                           "Diagnostics saved to /data/ps4guard/companion.log");
    } else if (!st.goldhen_detected) {
        draw_feedback_card(
            StatusKind::Error, kDangerBg, kDangerBorder, kDangerLight, "GoldHEN Not Detected",
            {"Activate GoldHEN first, then press Square to refresh status.",
             "PS4Guard requires GoldHEN for silent background auto-start."},
            "");
    } else if (st.usb_kill_switch_active) {
        draw_feedback_card(
            StatusKind::Warn, kWarnBg, kWarnBorder, kWarnLight, "USB Kill-Switch Active",
            {"Emergency bypass file (disable_guard.flag) was detected on USB.",
             "Unplug the USB drive to resume PS4Guard protection automatically."},
            "");
    } else if (!st.plugin_loader_enabled || !st.binloader_enabled) {
        std::vector<std::string> steps;
        if (!st.plugin_loader_enabled) {
            steps.push_back("1. GoldHEN -> Settings -> Plugins -> Enable Plugins Loader");
        }
        if (!st.binloader_enabled) {
            steps.push_back(std::string(steps.empty() ? "1. " : "2. ") +
                            "GoldHEN -> Settings -> Server -> Enable BinLoader Server");
        }
        draw_feedback_card(StatusKind::Warn, kWarnBg, kWarnBorder, kWarnLight,
                           "Action Needed in GoldHEN Settings", steps,
                           "Enable the setting above, then press Square to refresh.");
    } else if (!banner_msg.empty()) {
        const auto lines = wrap_text(banner_msg, 20, wrap_w, 3, false);
        draw_feedback_card(StatusKind::Ok, kSuccessBg, kSuccessBorder, kSuccessLight, "Completed",
                           lines, "You can now scan the QR code on the right with your phone.");
    } else if (all_ready) {
        draw_feedback_card(
            StatusKind::Ok, kCardBg, kSuccessBorder, kSuccessLight,
            "PS4Guard Is Active & Auto-Start Ready",
            {"You can close this app now. PS4Guard will start silently in the",
             "background every time GoldHEN loads - no PC required."},
            "Open the web dashboard on your phone anytime to manage accounts and limits.");
    } else {
        draw_feedback_card(
            StatusKind::Info, kCardBg, kPrimaryBorder, kPrimaryLight, "One-Time Setup",
            {"Press X to install PS4Guard, configure silent GoldHEN auto-start,",
             "and launch the background protection service immediately."},
            "Your existing GoldHEN plugins in plugins.ini will be preserved untouched.");
    }

    // Right Column: Connect Phone / QR Code Card
    const int rx = lx + lw + 36;
    const int rw = kWidth - rx - 72;
    const int rh = status_h + 24 + info_h;  // 800px, flush with left column
    const int rcx = rx + rw / 2;

    fill_rounded_rect(rx, ly, rw, rh, 20, kCardBg);
    draw_rounded_border(rx, ly, rw, rh, 20, 1.5f, kBorder);
    draw_text_centered_v(rcx, ly + 42, "Connect Your Phone", 26, kText, true);
    fill_rect(rx + 30, ly + 78, rw - 60, 1, kBorderSubtle);

    const std::string url = st.panel_url();
    if (st.service_running && !url.empty()) {
        draw_qr_code(rcx, ly + 106, 392, url);

        const int url_px = 26;
        const int url_w =
            std::min(rw - 64, std::max(440, measure_text_width(url, url_px, true) + 64));
        const int url_h = 62;
        const int url_y = ly + 528;
        fill_rounded_rect(rcx - url_w / 2, url_y, url_w, url_h, 14, kPrimaryBg);
        draw_rounded_border(rcx - url_w / 2, url_y, url_w, url_h, 14, 1.5f, kPrimary);
        draw_text_centered_v(rcx, url_y + url_h / 2, url, url_px, kPrimaryLight, true);

        draw_text_centered(rcx, ly + 622, "1. Connect your phone to the same Wi-Fi.", 20, kTextSoft,
                           false);
        draw_text_centered(rcx, ly + 660, "2. Scan the QR code or open the URL above.", 20,
                           kTextSoft, false);
        draw_text_centered(rcx, ly + 724, "PIN, limits, and app rules are managed from your phone.",
                           17, kDim, false);
    } else if (st.service_running) {
        draw_status_icon(rcx, ly + 310, 32, StatusKind::Ok);
        draw_text_centered(rcx, ly + 372, "Service Is Running", 28, kSuccessLight, true);
        draw_text_centered(rcx, ly + 432, "Connect your PS4 to Wi-Fi or LAN,", 20, kTextSoft, false);
        draw_text_centered(rcx, ly + 468, "then press Square to show the QR code.", 20, kMuted,
                           false);
    } else {
        const int box_w = rw - 72;
        const int box_h = 370;
        const int box_x = rx + 36;
        const int box_y = ly + 195;
        fill_rounded_rect(box_x, box_y, box_w, box_h, 18, kRowBg);
        draw_rounded_border(box_x, box_y, box_w, box_h, 18, 1.5f, kBorder);

        draw_shield_icon(rcx, box_y + 84, 72);
        draw_text_centered(rcx, box_y + 150, "One-Click Setup", 28, kText, true);
        draw_text_centered(rcx, box_y + 202, "Install service, enable GoldHEN auto-start,", 19,
                           kTextSoft, false);
        draw_text_centered(rcx, box_y + 234, "and launch PS4Guard in the background.", 19,
                           kTextSoft, false);

        const std::string cta = "Press to Install & Start";
        const int cta_w = 36 + 12 + measure_text_width(cta, 20, false);
        (void)draw_button_legend(rcx - cta_w / 2, box_y + 312, PsButton::Cross, cta, 20,
                                 kPrimaryLight);

        draw_text_centered(rcx, ly + 628, "QR code appears automatically once running.", 18, kDim,
                           false);
    }

    // Bottom Sleek Footer Action Bar
    const int footer_y = kHeight - 102;
    fill_rect(0, footer_y, kWidth, 102, kBarBg);
    fill_rect(0, footer_y, kWidth, 1, kBorder);

    const int footer_cy = footer_y + 51;
    std::string x_label = "Install & Start";
    if (st.is_up_to_date_and_running()) {
        x_label = "Up to Date";
    } else if (!st.needs_install_or_update()) {
        x_label = "Start Service";
    } else if (st.has_partial_or_full_install()) {
        x_label = "Update & Restart";
    }

    int fx = 72;
    fx += draw_button_legend(fx, footer_cy, PsButton::Cross, x_label, 20, kText) + 46;
    fx += draw_button_legend(fx, footer_cy, PsButton::Square, "Refresh", 20, kTextSoft) + 46;
    if (st.has_partial_or_full_install()) {
        fx += draw_button_legend(fx, footer_cy, PsButton::Triangle, "Uninstall", 20, kDangerLight) +
              46;
    }
    (void)draw_button_legend(fx, footer_cy, PsButton::Circle, "Exit", 20, kMuted);

    // Quiet right-aligned attribution
    const std::string repo = "github.com/JoKeR-707";
    const std::string brand = "PS4Guard";
    const int repo_w = measure_text_width(repo, 18, false);
    const int brand_w = measure_text_width(brand, 18, true);
    const int repo_x = kWidth - 72 - repo_w;
    const int dot_cx = repo_x - 16;
    const int brand_x = dot_cx - 16 - brand_w;
    draw_text_vcentered(brand_x, footer_cy, brand, 18, kMuted, true);
    draw_circle_aa(static_cast<float>(dot_cx), static_cast<float>(footer_cy), 3.0f, kDim);
    draw_text_vcentered(repo_x, footer_cy, repo, 18, kDim, false);

    present();
}

}  // namespace ps4guard::companion
