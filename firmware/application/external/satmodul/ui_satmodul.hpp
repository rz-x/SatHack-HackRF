/*
 * SatModul - main (and so far only) screen.
 *
 * Copyright (C) 2026 radon
 * GPL-3.0-or-later
 */

#ifndef __UI_SATMODUL_H__
#define __UI_SATMODUL_H__

#include "ui.hpp"
#include "ui_navigation.hpp"
#include "ui_widget.hpp"
#include "ui_receiver.hpp"
#include "app_settings.hpp"
#include "radio_state.hpp"
#include "transmitter_model.hpp"

#include "tx_guard.hpp"

#include <string>

namespace ui::external_app::satmodul {

using Mod = SatModulConfigureMessage::Mod;

// What a profile picks: the modem and whether G3RUH scrambling is on. The
// payload always goes out as an AX.25 UI frame - except CW, which keys it
// as Morse.
enum class Framing : uint8_t {
    Ax25,     // AX.25 UI frame in HDLC
    Morse,    // payload keyed as Morse
    Carrier,  // no data, key down for the whole burst
};

struct Profile {
    char name[18];
    Framing framing;
    Mod mod;
    uint16_t baud;
    uint16_t deviation_hz;  // FSK family; FM deviation for AFSK
    bool g3ruh;
};

class SatModulView : public View {
   public:
    SatModulView(NavigationView& nav);
    ~SatModulView() override;

    void focus() override;
    std::string title() const override { return "SatModul TX"; };

   private:
    static constexpr uint32_t sampling_rate = 2280000;  // proc_satmodul
    static constexpr size_t payload_max = 64;
    static constexpr rf::Frequency default_frequency = 433920000;

    static constexpr uint8_t profile_count = 13;
    static const Profile profiles[profile_count];

    const Profile& profile() const;
    uint8_t region_index() const;
    uint32_t occupied_bw_hz() const;
    uint32_t repeat() const;
    uint32_t airtime_ms() const;

    size_t build_stream();  // fills shared_memory.bb_data, returns the bit count
    void refresh();         // clamp the frequency, build the stream, update the texts
    void start_tx();
    void stop_tx();
    void on_tx_progress(const uint32_t progress, const bool done);
    void show_verdict(guard::Verdict verdict);

    NavigationView& nav_;

    // Saved between runs. The radio model is not (NO_RF below): start_tx()
    // sets frequency, gain and amp itself, and clamps the gain again.
    uint32_t region_setting{1};   // index into guard::regions, not saved
    std::string region_name{"EU433-LP"};  // saved: indexes move when the table changes
    uint32_t profile_setting{1};
    uint32_t gain_setting{0};
    uint32_t repeat_setting{1};
    rf::Frequency frequency_setting{default_frequency};
    std::string payload{"hello from satmodul"};

    TxRadioState radio_state_{
        default_frequency,
        1750000 /* bandwidth */,
        sampling_rate};
    app_settings::SettingsManager settings_{
        "tx_satmodul",
        app_settings::Mode::NO_RF,
        {
            {"region"sv, &region_name},
            {"profile"sv, &profile_setting},
            {"tx_gain"sv, &gain_setting},
            {"repeat"sv, &repeat_setting},
            {"frequency"sv, &frequency_setting},
            {"payload"sv, &payload},
        }};

    guard::TxAccount account_{};
    size_t stream_bits{0};
    bool tx_active{false};
    bool ready{false};

    Labels labels{
        {{0 * 8, 0 * 16}, "Satellite Modulation TX", Theme::getInstance()->fg_cyan->foreground},
        {{0 * 8, 1 * 16}, "Region:", Theme::getInstance()->fg_light->foreground},
        {{0 * 8, 2 * 16}, "Freq:", Theme::getInstance()->fg_light->foreground},
        {{0 * 8, 3 * 16}, "Profile:", Theme::getInstance()->fg_light->foreground},
        {{0 * 8, 4 * 16 + 8}, "Payload:", Theme::getInstance()->fg_light->foreground},
        {{0 * 8, 17 * 16}, "Lab tool. Cable + attenuator.", Theme::getInstance()->fg_yellow->foreground},
        {{0 * 8, 18 * 16}, "RF amp stays off.", Theme::getInstance()->fg_yellow->foreground},
        {{19 * 8, 1 * 16}, "Gain", Theme::getInstance()->fg_light->foreground},
        {{27 * 8, 1 * 16}, "dB", Theme::getInstance()->fg_light->foreground},
        {{19 * 8, 4 * 16 + 8}, "Repeat", Theme::getInstance()->fg_light->foreground},
    };

    OptionsField options_region{
        {9 * 8, 1 * 16},
        8,
        {}};

    NumberField field_gain{
        {24 * 8, 1 * 16},
        2,
        {0, 0},
        1,
        ' ',
        false};

    NumberField field_repeat{
        {26 * 8, 4 * 16 + 8},
        2,
        {1, 20},
        1,
        ' ',
        false};

    FrequencyField field_frequency{
        {9 * 8, 2 * 16},
        {433050000, 2483500000}};

    OptionsField options_profile{
        {9 * 8, 3 * 16},
        17,
        {}};

    Button button_payload{
        {0 * 8, 5 * 16 + 12, 30 * 8, 24},
        ""};

    Text text_chain{
        {0 * 8, 8 * 16, 30 * 8, 16},
        ""};

    Text text_airtime{
        {0 * 8, 9 * 16, 30 * 8, 16},
        ""};

    Button button_tx{
        {7 * 8, 11 * 16, 16 * 8, 32},
        "TX ONCE"};

    ProgressBar tx_progress{
        {1 * 8, 14 * 16, 28 * 8, 12}};

    Text text_status{
        {0 * 8, 15 * 16, 30 * 8, 16},
        "ready"};

    MessageHandlerRegistration message_handler_tx_progress{
        Message::ID::TXProgress,
        [this](const Message* const p) {
            const auto message = *reinterpret_cast<const TXProgressMessage*>(p);
            this->on_tx_progress(message.progress, message.done);
        }};
};

}  // namespace ui::external_app::satmodul

#endif  // __UI_SATMODUL_H__
