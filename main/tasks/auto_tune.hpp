#pragma once

#include <stdint.h>
#include "boards/board.h"

/**
 * @brief Malha fechada de Auto-Tune por temperatura, tensão de entrada (Vin) e eficiência (J/TH).
 *
 * Opera em RAM sobre Board::setTuningTarget() para não desgastar a memória NVS.
 */
class AutoTune {
  public:
    enum class State {
        IDLE,
        TESTING,
        LOCKED,
    };

    void step(Board *board, float chipTempC, float vrTempC, float vinV, float powerW, double hashrate1mGhs);

    const char *getStateName() const {
        switch (m_state) {
            case State::TESTING: return "TESTING";
            case State::LOCKED:  return "LOCKED";
            default:             return "IDLE";
        }
    }
    float getBestJth() const { return m_bestJth < 9000.0f ? m_bestJth : 0.0f; }
    int getBestFreqMhz() const { return m_bestFreqMhz; }
    int getBestVoltMv() const { return m_bestVoltMv; }

  private:
    static constexpr int kMinFreqMhz = 490;
    static constexpr int kMaxFreqMhz = 650;
    static constexpr int kMinVoltMv  = 1100;
    static constexpr int kMaxVoltMv  = 1225;
    static constexpr int kFreqStep   = 25;
    static constexpr int kVoltStep   = 25;

    static constexpr float kMaxChipTempC = 65.0f;
    static constexpr float kMaxVrTempC   = 75.0f;
    static constexpr float kSafeChipTempC = 60.0f;
    static constexpr float kSafeVrTempC   = 70.0f;
    static constexpr float kMinVinV       = 4.75f;

    static constexpr int64_t kCheckIntervalUs = 45LL * 1000000LL;
    static constexpr int64_t kCooldownUs      = 180LL * 1000000LL;
    static constexpr int64_t kLockDurationUs  = 1800LL * 1000000LL;

    State m_state = State::IDLE;
    int64_t m_lastCheckUs = 0;
    int64_t m_lastTuneUs  = 0;

    int m_bestFreqMhz = 0;
    int m_bestVoltMv  = 0;
    float m_bestJth   = 9999.0f;
    double m_bestHashGhs = 0.0;

    int m_prevFreqMhz = 0;
    int m_prevVoltMv  = 0;
    float m_prevJth   = 9999.0f;
    double m_prevHashGhs = 0.0;
};
