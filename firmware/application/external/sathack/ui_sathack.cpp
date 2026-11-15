/*
 * SatHack main view implementation - B0.2 skeleton.
 * GPL-3.0-or-later.
 */

#include "ui_sathack.hpp"

#include "baseband_api.hpp"
#include "portapack_shared_memory.hpp"

#include <cstring>

namespace ui::external_app::sathack {

void SatHackView::generate_frame() {
    // Fixed B0.2 pattern: preamble 0x55 x4, sync 0x2D 0xD4, payload "SATHACK-B02".
    // Replaced by satcore framing in B1.
    constexpr uint8_t frame[16] = {
        0x55, 0x55, 0x55, 0x55,       // preamble
        0x2D, 0xD4,                   // sync word (GFSK typical)
        'S', 'A', 'T', 'H', 'A', 'C', 'K',
        '-', 'B', '0'                 // payload marker
    };
    memcpy(shared_memory.bb_data.data, frame, frame_bytes);
}

void SatHackView::start_tx() {
    generate_frame();

    // B0.2 guard: hard frequency + zero gain (cable loopback levels).
    // Full tx_guard (band lock, deny list, power cap, duty governor) in B1.4.
    transmitter_model.set_target_frequency(default_frequency_hz);
    transmitter_model.set_rf_amp(false);
    transmitter_model.set_tx_gain(tx_gain_db);
    transmitter_model.enable();

    // stream_length bits, samples_per_bit at 2.28 Msps, deviation, progress id
    baseband::set_fsk_data(frame_bytes * 8, 2280000 / 9600, 5000, 32);
}

void SatHackView::on_tx_progress(const uint32_t progress_value, const bool done) {
    tx_progress.set_value(progress_value);
    if (done) {
        transmitter_model.disable();
        text_status.set("TX done (16 B frame)");
    }
}

SatHackView::SatHackView(NavigationView& nav __attribute__((unused))) {
    baseband::run_image(portapack::spi_flash::image_tag_fsktx);

    add_children({&labels,
                  &button_tx,
                  &tx_progress,
                  &text_status});

    button_tx.on_select = [this](Button&) {
        start_tx();
        text_status.set("transmitting...");
    };
}

SatHackView::~SatHackView() {
    transmitter_model.disable();
    baseband::shutdown();
}

void SatHackView::focus() {
    button_tx.focus();
}

}  // namespace ui::external_app::sathack
