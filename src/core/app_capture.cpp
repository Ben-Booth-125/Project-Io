/// @file app_capture.cpp
/// Frame capture + golden-image diffing — app::capture_frame, app::save_screenshot
/// and app::compare_to_golden. Extracted verbatim from app.cpp (BL-361);
/// behaviour unchanged.

#include "app.hpp"

#include "png_writer.hpp"

#include <SDL3/SDL.h>

#include "ui/pinned_panel.hpp" // the canvas pin's picture
#include "ui/text_fit.hpp"

#include <cstdio>
#include <cstring>
#include <filesystem>
#include <string>
#include <vector>

void app::capture_frame(const std::string& name)
{
    // A capture shows the ground complete for its own view (RENDERING.md § Resident
    // set, "Under --verify everything a frame draws is complete"). The canvas publishes
    // its request for the next frame's bake, so after a view change - a zoom, a pan, a
    // lens that hides the routes - settle until the canvas asks for nothing the tick has
    // not baked, and every chunk under the view has landed and uploaded. The 3D ground's
    // footprint follows the camera, so this matters there.
    if (m_ground_bake_all)
    {
        const auto same = [](const ground_request& a, const ground_request& b) {
            return a.body == b.body && a.valid == b.valid
                && a.x0 == b.x0 && a.y0 == b.y0 && a.x1 == b.x1 && a.y1 == b.y1 && a.draw_r == b.draw_r;
        };
        const auto settled = [&] {
            if (!m_ui.ground_req.valid || m_ui.ground_req.body == null_entity)
                return true; // no planetary ground on screen
            const ground_layer::stats s = m_ground.stats_snapshot();
            return same(m_ui.ground_req, m_ground_req_ticked) && s.view_final && s.pending_uploads == 0;
        };
        // The 3D pass draws from the previous frame's camera, so once the ground has
        // settled one more frame lets the drape and the culls catch up - most visibly
        // after the view crosses the wrap seam. Settled twice running, then capture.
        int run = 0;
        for (int i = 0; i < 8 && run < 2; ++i)
        {
            run = settled() ? run + 1 : 0;
            if (run < 2)
                render();
        }
    }
    m_capture_name      = name;
    m_capture_requested = true;
    ui::set_overflow_frame(name); // BL-215: overflow records name the capture they happened in
    render(); // composits the frame, then save_screenshot() runs before present
}

void app::read_canvas_pin_picture()
{
    if (m_ui.pinned.canvas.empty())
        return;
    const ui::canvas_view_rect v = ui::canvas_pin_view_rect(ImGui::GetIO().DisplaySize);
    const ImVec2   s = ImGui::GetIO().DisplayFramebufferScale;
    const SDL_Rect r = { static_cast<int>(v.x * s.x), static_cast<int>(v.y * s.y),
                         static_cast<int>(v.w * s.x), static_cast<int>(v.h * s.y) };
    SDL_SetRenderViewport(m_renderer, nullptr); // the rect is the window's
    SDL_Surface* raw  = SDL_RenderReadPixels(m_renderer, &r);
    SDL_Surface* rgba = raw ? SDL_ConvertSurface(raw, SDL_PIXELFORMAT_RGBA32) : nullptr;
    SDL_DestroySurface(raw);
    if (rgba)
        m_ui.pinned.canvas.back().rgb = ui::canvas_pin_picture(static_cast<const std::uint8_t*>(rgba->pixels),
                                                               rgba->w, rgba->h, rgba->pitch);
    else
        SDL_Log("Canvas pin picture failed: %s", SDL_GetError()); // the pin works without one
    SDL_DestroySurface(rgba);
}

void app::save_screenshot()
{
    SDL_Surface* surface = SDL_RenderReadPixels(m_renderer, nullptr);
    if (!surface)
    {
        SDL_Log("Screenshot failed: %s", SDL_GetError());
        m_capture_name.clear();
        return;
    }

    // Normalise to a known RGBA byte layout so the PNG writer can consume the
    // pixels directly regardless of the renderer's native backbuffer format.
    SDL_Surface* rgba = SDL_ConvertSurface(surface, SDL_PIXELFORMAT_RGBA32);
    SDL_DestroySurface(surface);
    if (!rgba)
    {
        SDL_Log("Screenshot convert failed: %s", SDL_GetError());
        m_capture_name.clear();
        return;
    }

    std::error_code ec;
    std::filesystem::create_directories("screenshots", ec);

    char path[256];
    if (!m_capture_name.empty())
        std::snprintf(path, sizeof(path), "screenshots/%s.png", m_capture_name.c_str());
    else
        std::snprintf(path, sizeof(path), "screenshots/io_%llu.png",
            static_cast<unsigned long long>(SDL_GetTicks()));

    if (write_png_rgba(path, rgba->w, rgba->h,
                       static_cast<const unsigned char*>(rgba->pixels), rgba->pitch))
        SDL_Log("Screenshot saved: %s", path);
    else
        SDL_Log("Screenshot save failed: %s", path);

    // Golden-image diffing (run_verify only — m_golden_dir is empty for an
    // interactive F12 capture). Bless overwrites the golden; otherwise, if a
    // golden exists, compare against it and emit an advisory PASS/FAIL + a diff
    // image. No golden present = capture-only, today's behaviour.
    if (!m_golden_dir.empty() && !m_capture_name.empty())
        compare_to_golden(m_capture_name, rgba);

    SDL_DestroySurface(rgba);
    m_capture_name.clear();
}

void app::compare_to_golden(const std::string& name, SDL_Surface* rgba)
{
    // Tolerance knobs (see DEVELOPMENT_PRACTICES.md § Visual verification): a pixel differs when its max R/G/B
    // channel delta exceeds T; the capture fails when the differing fraction
    // exceeds F. Per-check overrides via the Lua API are a future follow-on.
    constexpr int   k_pixel_threshold    = 8;      // T (0..255)
    constexpr float k_fail_fraction      = 0.005f; // F (0.5 %)

    const std::filesystem::path golden = std::filesystem::path{m_golden_dir} / (name + ".png");

    // Pack the captured surface into a contiguous stride = width*4 buffer (the
    // backbuffer pitch may carry row padding the diff/writer do not expect).
    const int w = rgba->w;
    const int h = rgba->h;
    std::vector<unsigned char> packed(static_cast<std::size_t>(w) * h * 4);
    const auto* src = static_cast<const unsigned char*>(rgba->pixels);
    for (int y = 0; y < h; ++y)
        std::memcpy(packed.data() + static_cast<std::size_t>(y) * w * 4,
                    src + static_cast<std::size_t>(y) * rgba->pitch,
                    static_cast<std::size_t>(w) * 4);

    if (m_verify_bless)
    {
        // --bless REFRESHES the curated golden set; it does not GROW it
        // (NR-237, Ben's ruling 2026-08-15: golden-diffing is demoted to a
        // small world-independent set; everywhere else captures are the
        // product and assertions are the verdict). A capture with no existing
        // golden stays capture-only even under --bless — otherwise one routine
        // bless pass silently resurrects the 200-file set the ruling retired.
        // Admitting a NEW surface to the set is a deliberate act: create the
        // file first (copy its capture into golden/) and bless it thereafter.
        if (!std::filesystem::exists(golden))
        {
            SDL_Log("Golden skipped (not in the curated set): %s", golden.string().c_str());
            return;
        }
        std::error_code ec;
        std::filesystem::create_directories(m_golden_dir, ec);
        if (write_png_rgba(golden.string(), w, h, packed.data(), w * 4))
            SDL_Log("Golden blessed: %s", golden.string().c_str());
        else
            SDL_Log("Golden bless failed: %s", golden.string().c_str());
        return;
    }

    std::vector<unsigned char> ref;
    int rw = 0, rh = 0;
    if (!read_png_rgba(golden.string(), ref, rw, rh))
    {
        SDL_Log("Golden compare: no golden for '%s' (capture-only)", name.c_str());
        return;
    }
    if (rw != w || rh != h)
    {
        SDL_Log("Golden FAIL %s: size mismatch (capture %dx%d vs golden %dx%d)",
                name.c_str(), w, h, rw, rh);
        ++m_verify_failures;
        ++m_verify_golden_failures;
        return;
    }

    std::error_code ec;
    std::filesystem::create_directories("screenshots/diff", ec);
    const std::string diff_path = "screenshots/diff/" + name + ".png";
    const float frac = diff_rgba(packed.data(), ref.data(), w, h, k_pixel_threshold, diff_path);

    if (frac > k_fail_fraction)
    {
        SDL_Log("Golden FAIL %s: %.4f%% differing (> %.4f%%); diff: %s",
                name.c_str(), frac * 100.0f, k_fail_fraction * 100.0f, diff_path.c_str());
        ++m_verify_failures;
        ++m_verify_golden_failures;
    }
    else
    {
        SDL_Log("Golden PASS %s: %.4f%% differing (<= %.4f%%)",
                name.c_str(), frac * 100.0f, k_fail_fraction * 100.0f);
    }
}

