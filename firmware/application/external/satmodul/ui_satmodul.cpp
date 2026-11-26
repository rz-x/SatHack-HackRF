/*
 * Copyright (C) 2026 radon
 * GPL-3.0-or-later
 */

#include "ui_satmodul.hpp"

#include "baseband_api.hpp"
#include "portapack.hpp"
#include "portapack_shared_memory.hpp"
#include "satcore.hpp"
#include "string_format.hpp"
#include "ui_textentry.hpp"

#include <ch.h>

using namespace portapack;

namespace ui::external_app::satmodul {

// Append only - the index is what ends up in the settings file.
const Profile SatModulView::profiles[profile_count] = {
    {"FSK 1200 AX.25", Framing::Ax25, Mod::FSK, 1200, 600, false},
    {"GFSK 9600 G3RUH", Framing::Ax25, Mod::GFSK_BT05, 9600, 3000, true},
    {"BPSK 1200 AX.25", Framing::Ax25, Mod::BPSK_SHAPED, 1200, 0, false},
    {"BPSK 9600 G3RUH", Framing::Ax25, Mod::BPSK_SHAPED, 9600, 0, true},
    {"AFSK 1200 AX.25", Framing::Ax25, Mod::AFSK, 1200, 3000, false},
    {"MSK 1200 AX.25", Framing::Ax25, Mod::FSK, 1200, 300, false},
    {"GMSK 4800 BT0.3", Framing::Ax25, Mod::GFSK_BT03, 4800, 1200, false},
    {"GMSK 9600 BT0.5", Framing::Ax25, Mod::GFSK_BT05, 9600, 2400, false},
    {"GMSK 19200 BT0.5", Framing::Ax25, Mod::GFSK_BT05, 19200, 4800, false},
    {"QPSK 9600 AX.25", Framing::Ax25, Mod::QPSK, 9600, 0, false},
    {"OQPSK 9600 AX.25", Framing::Ax25, Mod::OQPSK, 9600, 0, false},
    {"CW ID 20 Bd", Framing::Morse, Mod::CW, 20, 0, false},
    // 100 units of key-down at 20 Bd = 5 s of plain carrier, for checking
    // frequency and level on a receiver
    {"Carrier 5 s", Framing::Carrier, Mod::CW, 20, 0, false},
};

namespace {

bool is_fsk(Mod m) {
    return m == Mod::FSK || m == Mod::FSK_SHAPED || m == Mod::GFSK_BT05 || m == Mod::GFSK_BT03;
}

const char* mod_name(Mod m) {
    switch (m) {
        case Mod::FSK:
        case Mod::FSK_SHAPED:
            return "FSK";
        case Mod::GFSK_BT05:
            return "GFSK BT.5";
        case Mod::GFSK_BT03:
            return "GFSK BT.3";
        case Mod::AFSK:
            return "AFSK/FM";
        case Mod::BPSK:
        case Mod::BPSK_SHAPED:
            return "BPSK";
        case Mod::QPSK:
            return "QPSK";
        case Mod::OQPSK:
            return "OQPSK";
        default:
            return "CW";
    }
}

}  // namespace

const Profile& SatModulView::profile() const {
    return profiles[profile_setting < profile_count ? profile_setting : 0];
}

uint8_t SatModulView::region_index() const {
    return region_setting < guard::region_count ? (uint8_t)region_setting : 0;
}

// Ballpark occupied bandwidth. Errs wide, it only feeds the band-edge check.
uint32_t SatModulView::occupied_bw_hz() const {
    const Profile& p = profile();
    if (is_fsk(p.mod)) return 2u * p.deviation_hz + p.baud;       // Carson
    if (p.mod == Mod::AFSK) return 2u * (p.deviation_hz + 2200);  // Carson, top tone 2200 Hz
    if (p.mod == Mod::QPSK || p.mod == Mod::OQPSK) return p.baud;  // main lobe, 2 x symbol rate
    if (p.mod == Mod::CW) return 500;
    return 2u * p.baud;  // BPSK main lobe
}

uint32_t SatModulView::repeat() const {
    return profile().framing == Framing::Carrier ? 1 : repeat_setting;
}

uint32_t SatModulView::airtime_ms() const {
    const uint64_t bits = (uint64_t)stream_bits * repeat();
    return (uint32_t)((bits * 1000u + profile().baud - 1) / profile().baud);
}

size_t SatModulView::build_stream() {
    const Profile& p = profile();
    uint8_t* const out = shared_memory.bb_data.data;
    const size_t out_size = sizeof(shared_memory.bb_data.data);

    if (p.framing == Framing::Carrier) {
        for (size_t i = 0; i < 13; i++) out[i] = 0xFF;
        return 100;
    }
    if (p.framing == Framing::Morse)
        return satcore::morse_encode(payload.data(), payload.size(), out, out_size);

    uint8_t frame[satcore::ax25_ui_overhead + payload_max];
    const size_t payload_len = payload.size() < payload_max ? payload.size() : payload_max;
    const size_t frame_len = satcore::ax25_ui_frame(
        "CQ", 0, "N0CALL", 0,
        (const uint8_t*)payload.data(), payload_len,
        frame, sizeof(frame));
    if (frame_len == 0) return 0;

    // ~50 ms of flags up front so the far end can find the clock (and, with
    // G3RUH, get its descrambler in step)
    const satcore::HdlcConfig cfg{
        (uint16_t)(p.baud / 160),
        2,
        true,
        p.g3ruh};
    return satcore::hdlc_encode(frame, frame_len, cfg, out, out_size);
}

void SatModulView::refresh() {
    if (!ready || tx_active) return;

    const rf::Frequency clamped = guard::snap_to_region(field_frequency.value(), occupied_bw_hz(), region_index());
    if (clamped != field_frequency.value()) {
        field_frequency.set_value(clamped);  // calls refresh() again through on_change
        return;
    }
    frequency_setting = clamped;

    stream_bits = build_stream();

    const Profile& p = profile();
    std::string chain = mod_name(p.mod);
    chain += " " + to_string_dec_uint(p.baud);
    if (p.deviation_hz) chain += " dev " + to_string_dec_uint(p.deviation_hz);
    if (p.framing == Framing::Carrier)
        chain = "plain carrier";
    else if (p.framing == Framing::Morse)
        chain += " Morse";
    else
        chain += p.g3ruh ? " AX25 G3RUH" : " AX25";
    text_chain.set(chain);

    std::string airtime = to_string_dec_uint(stream_bits) + " bit";
    if (repeat() > 1) airtime += " x" + to_string_dec_uint(repeat());
    airtime += " " + to_string_dec_uint(airtime_ms()) + " ms bw " + to_string_dec_uint(occupied_bw_hz());
    text_airtime.set(airtime);

    button_payload.set_text(payload.empty() ? "<empty>" : payload.substr(0, 28));
}

void SatModulView::show_verdict(guard::Verdict verdict) {
    switch (verdict) {
        case guard::Verdict::Allowed:
            text_status.set("ready");
            break;
        case guard::Verdict::Denied:
            text_status.set("REFUSED: protected band");
            break;
        case guard::Verdict::OutOfBand:
            text_status.set("REFUSED: outside region band");
            break;
        case guard::Verdict::TooWide:
            text_status.set("REFUSED: bandwidth > class");
            break;
        case guard::Verdict::TooLong:
            text_status.set("REFUSED: max " + to_string_dec_uint(guard::max_tx_ms(region_index())) + " ms per TX");
            break;
        case guard::Verdict::DutyCycle:
            text_status.set("REFUSED: duty-cycle limit");
            break;
        default:
            text_status.set("REFUSED: bad region");
            break;
    }
}

void SatModulView::start_tx() {
    if (tx_active) return;

    refresh();
    if (stream_bits == 0) {
        text_status.set("REFUSED: frame too long");
        return;
    }

    const uint8_t region = region_index();
    const rf::Frequency frequency = field_frequency.value();
    const uint32_t airtime = airtime_ms();

    const guard::Verdict verdict = guard::check_tx(frequency, occupied_bw_hz(), region, airtime);
    if (verdict != guard::Verdict::Allowed) {
        show_verdict(verdict);
        return;
    }

    const uint32_t now = chTimeNow();  // CH_FREQUENCY is 1000: ticks are ms
    const uint32_t wait = account_.wait_ms(now, airtime, region);
    if (wait != 0) {
        // either the hourly duty budget is spent or the region wants a pause
        // between bursts (US/CA 433)
        if (wait >= 120000)
            text_status.set("REFUSED: wait " + to_string_dec_uint((wait + 59999) / 60000) + " min");
        else
            text_status.set("REFUSED: wait " + to_string_dec_uint((wait + 999) / 1000) + " s");
        return;
    }
    account_.add(now, airtime, region);

    // Don't trust whatever the last app left in the radio model.
    transmitter_model.set_target_frequency(frequency);
    transmitter_model.set_rf_amp(false);
    const uint8_t cap = guard::tx_gain_cap_db(region);
    transmitter_model.set_tx_gain(gain_setting > cap ? cap : (uint8_t)gain_setting);
    transmitter_model.set_sampling_rate(sampling_rate);
    transmitter_model.set_baseband_bandwidth(1750000);
    transmitter_model.enable();

    const uint32_t total_bits = stream_bits * repeat();
    const uint32_t notice = total_bits / 64 + 1;
    tx_progress.set_max(total_bits / notice);
    tx_progress.set_value(0);
    tx_active = true;
    // what the radio really got - the global "TX gain max" in Mayhem's
    // settings can still cut it down
    text_status.set("TX " + to_string_short_freq(frequency) + " " + to_string_dec_uint(transmitter_model.tx_gain()) + " dB");

    const Profile& p = profile();
    baseband::set_satmodul_config(SatModulConfigureMessage{p.baud, p.deviation_hz, (uint8_t)p.mod, stream_bits, notice, (uint16_t)repeat()});
}

void SatModulView::stop_tx() {
    transmitter_model.disable();
    baseband::set_satmodul_config(SatModulConfigureMessage{0, 0, 0, 0, 0});
    tx_active = false;
}

void SatModulView::on_tx_progress(const uint32_t progress_value, const bool done) {
    if (!tx_active) return;
    tx_progress.set_value(progress_value);
    if (done) {
        stop_tx();
        text_status.set("TX done, " + to_string_dec_uint(airtime_ms()) + " ms, " + to_string_dec_uint(transmitter_model.tx_gain()) + " dB");
    }
}

SatModulView::SatModulView(NavigationView& nav)
    : nav_{nav} {
    baseband::run_image(portapack::spi_flash::image_tag_satmodul);

    add_children({&labels,
                  &options_region,
                  &field_gain,
                  &field_repeat,
                  &field_frequency,
                  &options_profile,
                  &button_payload,
                  &text_chain,
                  &text_airtime,
                  &button_tx,
                  &tx_progress,
                  &text_status});

    OptionsField::options_t region_options;
    for (uint8_t i = 0; i < guard::region_count; i++)
        region_options.emplace_back(guard::regions[i].name, i);
    options_region.set_options(std::move(region_options));

    OptionsField::options_t profile_options;
    for (uint8_t i = 0; i < profile_count; i++)
        profile_options.emplace_back(profiles[i].name, i);
    options_profile.set_options(std::move(profile_options));

    if (payload.size() > payload_max) payload.resize(payload_max);

    for (uint8_t i = 0; i < guard::region_count; i++)
        if (region_name == guard::regions[i].name) region_setting = i;
    options_region.set_selected_index(region_index(), false);
    options_profile.set_selected_index(profile_setting < profile_count ? profile_setting : 0, false);

    // Digit editing is fine: whatever gets typed, refresh() snaps it back into
    // the region band.
    field_frequency.set_allow_digit_mode(true);
    field_frequency.set_step(25000);
    field_frequency.set_value(frequency_setting);

    // The gain range follows the region: lower ERP limit, lower cap.
    auto update_gain_range = [this]() {
        const uint8_t cap = guard::tx_gain_cap_db(region_index());
        if (gain_setting > cap) gain_setting = cap;
        field_gain.set_range(0, cap);
        field_gain.set_value(gain_setting, false);
    };
    update_gain_range();
    field_gain.on_change = [this](int32_t v) {
        gain_setting = v;
    };

    if (repeat_setting < 1 || repeat_setting > 20) repeat_setting = 1;
    field_repeat.set_value(repeat_setting, false);
    field_repeat.on_change = [this](int32_t v) {
        repeat_setting = v;
        refresh();
    };

    options_region.on_change = [this, update_gain_range](size_t index, OptionsField::value_t) {
        region_setting = index;
        region_name = guard::regions[region_index()].name;
        update_gain_range();
        refresh();
    };
    options_profile.on_change = [this](size_t index, OptionsField::value_t) {
        profile_setting = index;
        refresh();
    };
    field_frequency.on_change = [this](rf::Frequency) {
        refresh();
    };

    button_payload.on_select = [this](Button&) {
        if (tx_active) return;
        text_prompt(nav_, payload, payload_max, ENTER_KEYBOARD_MODE_ALPHA, [this](std::string&) {
            refresh();
        });
    };

    button_tx.on_select = [this](Button&) {
        start_tx();
    };

    ready = true;
    refresh();
}

SatModulView::~SatModulView() {
    transmitter_model.disable();
    baseband::shutdown();
}

void SatModulView::focus() {
    button_tx.focus();
}

}  // namespace ui::external_app::satmodul
