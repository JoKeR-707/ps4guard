#include <cstdint>
#include <string>

#include <orbis/NetCtl.h>
#include <orbis/Pad.h>
#include <orbis/SystemService.h>
#include <orbis/UserService.h>
#include <orbis/libkernel.h>

#include "installer.h"
#include "ui_fb.h"

namespace {

using namespace ps4guard::companion;

std::int32_t resolve_active_user() {
    std::int32_t uid = -1;
    if (sceUserServiceGetForegroundUser(&uid) == 0 && uid >= 0) {
        return uid;
    }
    if (sceUserServiceGetInitialUser(&uid) == 0 && uid >= 0) {
        return uid;
    }
    return -1;
}

}  // namespace

int main() {
    (void)sceSystemServiceHideSplashScreen();

    OrbisUserServiceInitializeParams user_params{};
    user_params.priority = ORBIS_KERNEL_PRIO_FIFO_NORMAL;
    (void)sceUserServiceInitialize(&user_params);
    (void)sceNetCtlInit();
    (void)scePadInit();

    const std::int32_t user_id = resolve_active_user();
    const int pad_handle = scePadOpen(user_id, 0, 0, nullptr);

    FbUi ui;
    if (!ui.init()) {
        for (;;) {
            sceKernelUsleep(100000);
        }
    }

    CompanionStatus status = probe_companion_status(user_id);
    UiScreen screen = UiScreen::Dashboard;
    std::string banner_msg;
    bool banner_err = false;
    bool dirty = true;

    std::uint32_t prev_buttons = 0;

    for (;;) {
        if (dirty) {
            ui.render(status, screen, banner_msg, banner_err, false);
            dirty = false;
        }

        if (pad_handle >= 0) {
            OrbisPadData pad_data{};
            if (scePadReadState(pad_handle, &pad_data) == 0) {
                const std::uint32_t cur = pad_data.buttons;
                const std::uint32_t newly_pressed = cur & ~prev_buttons;
                prev_buttons = cur;

                if (status.admin_blocked) {
                    if (newly_pressed & ORBIS_PAD_BUTTON_CIRCLE) {
                        break;
                    }
                } else if (screen == UiScreen::ConfirmUninstall) {
                    if (newly_pressed & ORBIS_PAD_BUTTON_CIRCLE) {
                        screen = UiScreen::Dashboard;
                        dirty = true;
                    } else if (newly_pressed & ORBIS_PAD_BUTTON_CROSS) {
                        ui.render(status, UiScreen::Dashboard, "Uninstalling PS4Guard...", false,
                                  true);
                        const ActionResult res = uninstall_and_cleanup(user_id);
                        status = probe_companion_status(user_id);
                        banner_msg = res.message;
                        banner_err = !res.ok;
                        screen = res.ok ? UiScreen::UninstallDone : UiScreen::Dashboard;
                        dirty = true;
                    }
                } else if (screen == UiScreen::UninstallDone) {
                    if (newly_pressed & ORBIS_PAD_BUTTON_CIRCLE) {
                        break;
                    }
                } else {
                    if (newly_pressed & ORBIS_PAD_BUTTON_CIRCLE) {
                        break;
                    }
                    if (newly_pressed & ORBIS_PAD_BUTTON_SQUARE) {
                        status = probe_companion_status(user_id);
                        banner_msg.clear();
                        banner_err = false;
                        dirty = true;
                    }
                    if (newly_pressed & ORBIS_PAD_BUTTON_CROSS) {
                        if (status.is_up_to_date_and_running()) {
                            banner_msg = "PS4Guard v" + status.live_daemon_version +
                                         " is already up to date and running.";
                            banner_err = false;
                            dirty = true;
                        } else {
                            const bool need_install = status.needs_install_or_update();
                            ui.render(status, UiScreen::Dashboard,
                                      need_install ? "Installing & starting PS4Guard..."
                                                   : "Starting PS4Guard service...",
                                      false, true);
                            const ActionResult res = need_install
                                                         ? install_or_update_and_start(user_id)
                                                         : start_service_only();
                            status = probe_companion_status(user_id);
                            banner_msg = res.message;
                            banner_err = !res.ok;
                            dirty = true;
                        }
                    }
                    if ((newly_pressed & ORBIS_PAD_BUTTON_TRIANGLE) &&
                        status.has_partial_or_full_install()) {
                        screen = UiScreen::ConfirmUninstall;
                        dirty = true;
                    }
                }
            }
        }

        sceKernelUsleep(16000);
    }

    if (pad_handle >= 0) {
        (void)scePadClose(pad_handle);
    }
    sceNetCtlTerm();
    (void)sceUserServiceTerminate();
    (void)sceSystemServiceLoadExec("exit", nullptr);
    return 0;
}
