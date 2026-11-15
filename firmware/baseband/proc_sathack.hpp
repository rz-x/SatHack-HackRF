/*
 * SatHack baseband processor (B0.3 spike) - streamed bit FIFO + BPSK/GFSK
 * shaped by lookup table at 2.28 Msps.
 *
 * Copyright (C) 2026 radon. GPL-3.0-or-later (PLAN ADR-006).
 *
 * Design (SPEC section 1, ADR-005):
 * - M4 pulls BITS from the shared-memory bit FIFO via StreamOutput (the
 *   512-byte bb_data buffer is smaller than one RS+conv frame, so the M0 app
 *   refills while TX runs - same plumbing FlipperTX uses).
 * - Modulation: bit -> complex sample via a small LUT over the phase
 *   accumulator (no per-sample FIR):
 *     BPSK  : phase step fixed, LUT selects 0/180 deg (rect or RRC-shaped
 *             amplitude ramp from the table)
 *     GFSK  : two phase steps (+/-deviation), BT shaping folded into the
 *             transition ramp of the LUT
 *   Sample rate fixed at 2.28 Msps (proc_fsk/proc_bint_stream_tx precedent).
 *
 * SPIKE MEASUREMENTS (B0.3 exit criteria): M4 load and the image size are
 * recorded in the build log (memory-usage print) and docs/adr/ADR-007.
 */

#ifndef __PROC_SATHACK_HPP__
#define __PROC_SATHACK_HPP__

#include "baseband_processor.hpp"
#include "baseband_thread.hpp"
#include "stream_output.hpp"
#include "event_m4.hpp"

#include <cstdint>

#define SATHACK_SAMPLERATE 2280000U

namespace sathack {

// Modulation selector (matches SPEC section 2.2 v1 set; v2 adds GMSK/QPSK).
enum class Mod : uint8_t {
    BPSK_RECT = 0,
    BPSK_RRC = 1,
    GFSK = 2,
    AFSK = 3,  // not in the spike; placeholder
};

struct Config {
    uint32_t samples_per_bit;  // at SATHACK_SAMPLERATE
    uint32_t deviation_hz;     // GFSK only
    Mod mod;
    uint32_t stream_length_bits;
    uint32_t progress_notice;  // report every N bits
};

}  // namespace sathack

class SatHackProcessor : public BasebandProcessor {
   public:
    SatHackProcessor();
    ~SatHackProcessor() = default;

    void execute(const buffer_c8_t& buffer) override;
    void on_message(const Message* const message) override;

   private:
    void write_sample_lut(const buffer_c8_t& buffer, size_t i, uint8_t lut_index);

    sathack::Config cfg{};
    bool configured{false};

    // bit FIFO (M0 refills through baseband::set_fifo_data / StreamOutput)
    std::unique_ptr<StreamOutput> stream{};

    // per-bit state
    uint32_t sample_count{0};
    uint64_t bit_count{0};

    // phase accumulator (32-bit, 2pi = 2^32), proc_fsk precedent
    uint32_t phase{0};
    uint32_t phase_step_bpsk{0};
    int32_t deviation_delta{0};

    // LUT shaping state: transition between amplitude levels across the bit
    uint8_t lut_step{0};   // current LUT position 0..LUT_N-1
    int8_t level_target{1};

    TXProgressMessage txprogress_message{};

    /* NB: Threads should be the last members in the class definition. */
    BasebandThread baseband_thread{
        SATHACK_SAMPLERATE, this, baseband::Direction::Transmit};
};

#endif /*__PROC_SATHACK_HPP__*/
