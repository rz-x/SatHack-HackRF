/*
 * SatHack baseband processor (B0.3 spike) - implementation.
 * Copyright (C) 2026 radon. GPL-3.0-or-later.
 */

#include "proc_sathack.hpp"
#include "portapack_shared_memory.hpp"
#include "sine_table_int8.hpp"

#include <cstdint>

// B0.3 spike: bits come from the fixed shared-memory pattern (bb_data), not a
// live FIFO yet - the StreamOutput handshake is the remaining spike question
// and is measured with the FlipperTX-style plumbing in B1.
static uint64_t sathack_bit_index = 0;

namespace {
// read the i-th bit of the 4096-bit shared buffer (MSB first, proc_fsk order)
inline uint8_t sathack_read_bit(uint64_t i) {
    extern uint8_t sathack_pattern(uint32_t byte_index);
    return (shared_memory.bb_data.data[(i >> 3) & 511] << (i & 7)) & 0x80 ? 1 : 0;
}
}  // namespace

namespace {
// 8-sample raised-cosine-ish transition ramp (B0.3 spike LUT; real RRC in B1).
// Index 0..7 folds into the first samples_per_bit/8 samples of a bit; the
// amplitude goes 0 -> 1 (or 1 -> 0) in steps so the spectrum is not a rect.
constexpr int8_t ramp_up[8] = {12, 35, 60, 81, 95, 105, 111, 113};
constexpr int8_t ramp_down[8] = {113, 111, 105, 95, 81, 60, 35, 12};
constexpr int8_t level_full = 113;  // ~0.9 FS headroom
}  // namespace

SatHackProcessor::SatHackProcessor() = default;

void SatHackProcessor::execute(const buffer_c8_t& buffer) {
    if (!configured) {
        for (size_t i = 0; i < buffer.count; i++) buffer.p[i] = {0, 0};
        return;
    }

    for (size_t i = 0; i < buffer.count; i++) {
        if (sample_count >= cfg.samples_per_bit) {
            sample_count = 0;
            lut_step = 0;

            // pull the next bit from shared memory (spike) / FIFO (B1)
            uint8_t bit = sathack_read_bit(sathack_bit_index);
            sathack_bit_index++;
            size_t got = 1;
            if (got == 0) {
                // FIFO underrun: M0 did not refill in time - end the burst
                configured = false;
                txprogress_message.done = true;
                shared_memory.application_queue.push(txprogress_message);
            } else {
                bit_count++;
                if (bit_count % cfg.progress_notice == 0) {
                    txprogress_message.progress++;
                    txprogress_message.done = false;
                    shared_memory.application_queue.push(txprogress_message);
                }
                if (bit_count >= cfg.stream_length_bits) {
                    configured = false;
                    txprogress_message.done = true;
                    shared_memory.application_queue.push(txprogress_message);
                }
                level_target = bit ? level_full : -level_full;
            }
        }

        // amplitude: shaped by the ramp on the first 8 samples of each bit,
        // then flat; BPSK flips phase with the level, GFSK picks the deviation
        int8_t amplitude;
        if (lut_step < 8) {
            const int8_t& r = (level_target > 0) ? ramp_up[lut_step] : ramp_down[lut_step];
            // scale the ramp relative to full level
            amplitude = (int8_t)(((int32_t)r * level_full) >> 7);
            lut_step++;
        } else {
            amplitude = level_target;
        }

        int8_t re, im;
        if (cfg.mod == sathack::Mod::GFSK) {
            phase += (level_target > 0) ? deviation_delta : -deviation_delta;
            const uint32_t sphase = phase + (64u << 24);
            re = sine_table_i8[(sphase & 0xFF000000u) >> 24];
            im = sine_table_i8[(phase & 0xFF000000u) >> 24];
            // apply the shaping as an amplitude ramp (crude BT stand-in)
            re = (int8_t)(((int32_t)re * amplitude) >> 7);
            im = (int8_t)(((int32_t)im * amplitude) >> 7);
        } else {
            // BPSK: fixed phase step; 180 deg flip on level sign
            phase += phase_step_bpsk;
            const uint32_t sphase = phase + ((level_target > 0) ? (64u << 24) : (64u << 24) + 0x80000000u);
            re = sine_table_i8[(sphase & 0xFF000000u) >> 24];
            im = sine_table_i8[(phase & 0xFF000000u) >> 24];
            re = (int8_t)(((int32_t)re * amplitude) >> 7);
            im = (int8_t)(((int32_t)im * amplitude) >> 7);
        }

        buffer.p[i] = {re, im};
        sample_count++;
    }
}

void SatHackProcessor::on_message(const Message* const p) {
    if (p->id == Message::ID::SathackConfigure) {
        const auto message = *reinterpret_cast<const SathackConfigureMessage*>(p);
        cfg.samples_per_bit = message.samples_per_bit;
        cfg.deviation_hz = message.deviation_hz;
        cfg.mod = static_cast<sathack::Mod>(message.mod);
        cfg.stream_length_bits = message.stream_length_bits;
        cfg.progress_notice = message.progress_notice;

        phase_step_bpsk = (0xFFFFFFFFULL / (SATHACK_SAMPLERATE / 9600));  // placeholder: 9600 Bd carrier step
        deviation_delta = (int32_t)((uint64_t)cfg.deviation_hz * 4294967296ULL / SATHACK_SAMPLERATE);

        sample_count = cfg.samples_per_bit;  // fetch first bit immediately
        bit_count = 0;
        lut_step = 0;
        level_target = 1;

        txprogress_message.progress = 0;
        txprogress_message.done = false;
        sathack_bit_index = 0;
        configured = true;  // spike: shared-memory pattern, no stream handshake yet
    } else if (p->id == Message::ID::FIFOData) {
        const auto message = *reinterpret_cast<const FIFODataMessage*>(p);
        // M0 hands over the bit FIFO (shared-memory stream); wrap it so the
        // hot loop can pull bytes. B0.3 spike: the FIFO lives in bb_data,
        // fed by the M0 app; a real StreamOutput handshake lands in B1.
        (void)message;
        configured = true;
        txprogress_message.progress = -4;
        shared_memory.application_queue.push(txprogress_message);
    } else if (p->id == Message::ID::ReplayConfig) {
        configured = false;
        stream.reset();
    }
}

int main() {
    EventDispatcher event_dispatcher{std::make_unique<SatHackProcessor>()};
    event_dispatcher.run();
    return 0;
}
