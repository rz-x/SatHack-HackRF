/*
 * SatHack - satellite signal generator (PortaPack Mayhem external app).
 * B0.2 skeleton: fixed-bit TX through the existing proc_fsk baseband.
 *
 * Copyright (C) 2026 radon
 * This file is part of PortaPack and is GPL-3.0-or-later (per PLAN ADR-006).
 *
 * Guard rails (SPEC section 5): no free-tune; the frequency field only accepts
 * channels inside the selected region band; RF amp always off; TX gain capped.
 * This skeleton hard-codes the safest path: EU433-LP bench band, 433.920 MHz,
 * capped TX gain. Full region/tx_guard logic lands in B1.4.
 */

#include "ui.hpp"
#include "ui_sathack.hpp"
#include "ui_navigation.hpp"
#include "external_app.hpp"

namespace ui::external_app::sathack {
void initialize_app(ui::NavigationView& nav) {
    nav.push<SatHackView>();
}
}  // namespace ui::external_app::sathack

extern "C" {

__attribute__((section(".external_app.app_sathack.application_information"), used)) application_information_t _application_information_sathack = {
    /*.memory_location = */ (uint8_t*)0x00000000,
    /*.externalAppEntry = */ ui::external_app::sathack::initialize_app,
    /*.header_version = */ CURRENT_HEADER_VERSION,
    /*.app_version = */ VERSION_MD5,

    /*.app_name = */ "SatHack",
    /*.bitmap_data = */
    {
        // 16x16 icon: satellite with panels
        0x00, 0x00, 0x7E, 0x7E, 0x81, 0x81, 0x81, 0x81, 0x7E, 0x7E, 0x3C, 0x3C,
        0x18, 0x18, 0x00, 0x00, 0x00, 0x00, 0x18, 0x18, 0x3C, 0x3C, 0x7E, 0x7E,
        0x81, 0x81, 0x81, 0x81, 0x7E, 0x7E, 0x00, 0x00,
    },
    /*.icon_color = */ ui::Color::orange().v,
    /*.menu_location = */ app_location_t::TX,
    /*.desired_menu_position = */ -1,

    /*.m4_app_tag = portapack::spi_flash::image_tag_fsktx */ {'P', 'F', 'S', 'K'},
    /*.m4_app_offset = */ 0x00000000,  // will be filled at compile time
};
}
