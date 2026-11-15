/*
 * SatHack main view - B0.2 skeleton.
 * GPL-3.0-or-later. Guard rails per SPEC section 5: band lock, no free-tune,
 * power cap. Fixed frame, fixed frequency until B1 (profiles + UI tabs).
 */

#ifndef __UI_SATHACK_H__
#define __UI_SATHACK_H__

#include "ui.hpp"
#include "ui_navigation.hpp"
#include "ui_widget.hpp"
#include "transmitter_model.hpp"

namespace ui::external_app::sathack {

class SatHackView : public View {
   public:
    SatHackView(NavigationView& nav);
    ~SatHackView() override;

    void focus() override;
    std::string title() const override { return "SatHack"; };

   private:
    void start_tx();
    void on_tx_progress(const uint32_t progress, const bool done);

    // B0.2 skeleton constants - replaced by profiles in B1.
    static constexpr uint32_t default_frequency_hz = 433920000;  // EU433-LP band (ISM 433)
    static constexpr uint8_t tx_gain_db = 0;                     // RF amp off, gain 0: bench-capped
    static constexpr size_t frame_bytes = 16;                    // preamble + sync + payload

    Labels labels{
        {{0 * 8, 0 * 16}, "SatHack v0.1 (B0.2)", Color::light_grey()},
        {{0 * 8, 2 * 16}, "Fixed frame via proc_fsk", Color::grey()},
        {{0 * 8, 3 * 16}, "Freq 433.920 MHz EU433-LP", Color::light_grey()},
        {{0 * 8, 4 * 16}, "Mode: CABLE ONLY (skeleton)", Color::yellow()},
    };

    Button button_tx{
        {2 * 8, 6 * 16, 12 * 8, 32},
        "TX ONCE"};

    ProgressBar tx_progress{
        {2 * 8, 9 * 16, 12 * 8, 16}};

    Text text_status{
        {0 * 8, 11 * 16, 19 * 8, 16},
        "ready"};

    TransmitterModel transmitter_model{};

    void generate_frame();

    MessageHandlerRegistration message_handler_tx_progress{
        Message::ID::TXProgress,
        [this](const Message* const p) {
            const auto message = *reinterpret_cast<const TXProgressMessage*>(p);
            this->on_tx_progress(message.progress, message.done);
        }};
};

}  // namespace ui::external_app::sathack

#endif  // __UI_SATHACK_H__
