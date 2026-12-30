#include "auto_tune.hpp"

#include <algorithm>
#include "esp_log.h"
#include "esp_timer.h"

static const char *TAG = "auto_tune";

void AutoTune::step(Board *board, float chipTempC, float vrTempC, float vinV, float powerW, double hashrate1mGhs)
{
    if (!board || !board->isInitialized() || board->isShutdown()) {
        return;
    }

    const int64_t nowUs = esp_timer_get_time();
    if (m_lastCheckUs != 0 && (nowUs - m_lastCheckUs) < kCheckIntervalUs) {
        return;
    }
    m_lastCheckUs = nowUs;

    int curFreq = board->getAsicFrequency();
    int curVolt = board->getAsicVoltageMillis();

    // 1. Proteção térmica e de tensão de entrada (age imediatamente a cada 45 s)
    if (chipTempC > kMaxChipTempC || vrTempC > kMaxVrTempC) {
        int nextFreq = std::max(kMinFreqMhz, curFreq - kFreqStep);
        int nextVolt = (vrTempC > kMaxVrTempC || curFreq <= 500) ? std::max(kMinVoltMv, curVolt - kVoltStep) : curVolt;
        if (nextFreq != curFreq || nextVolt != curVolt) {
            ESP_LOGW(TAG, "Proteção térmica (ASIC=%.1f°C VR=%.1f°C): %dMHz/%dmV -> %dMHz/%dmV",
                     chipTempC, vrTempC, curFreq, curVolt, nextFreq, nextVolt);
            board->setTuningTarget(nextFreq, nextVolt);
            m_state = State::LOCKED;
            m_lastTuneUs = nowUs;
        }
        return;
    }

    if (vinV > 0.5f && vinV < kMinVinV) {
        int nextFreq = std::max(kMinFreqMhz, curFreq - kFreqStep);
        if (nextFreq != curFreq) {
            ESP_LOGW(TAG, "Proteção Vin baixa (%.2fV < %.2fV): %dMHz -> %dMHz", vinV, kMinVinV, curFreq, nextFreq);
            board->setTuningTarget(nextFreq, curVolt);
            m_state = State::LOCKED;
            m_lastTuneUs = nowUs;
        }
        return;
    }

    // Só otimiza eficiência quando já há leitura válida de hashrate e potência
    if (hashrate1mGhs <= 50.0 || powerW <= 1.0f) {
        return;
    }

    const float curJth = powerW / (float) (hashrate1mGhs / 1000.0);

    if (m_state == State::LOCKED) {
        if ((nowUs - m_lastTuneUs) < kLockDurationUs) {
            return;
        }
        m_state = State::IDLE;
    }

    if (m_lastTuneUs != 0 && (nowUs - m_lastTuneUs) < kCooldownUs) {
        return;
    }

    // Avalia resultado de um passo de teste anterior
    if (m_state == State::TESTING) {
        const bool hashOk = hashrate1mGhs >= m_prevHashGhs * 0.94;
        const bool effBetter = (curJth < m_bestJth) || (curJth <= m_bestJth * 1.015f && hashrate1mGhs >= m_bestHashGhs);

        if (hashOk && effBetter) {
            m_bestFreqMhz = curFreq;
            m_bestVoltMv = curVolt;
            m_bestJth = curJth;
            m_bestHashGhs = hashrate1mGhs;
            ESP_LOGI(TAG, "Novo ponto ótimo: %dMHz/%dmV -> %.2f J/TH (%.0f GH/s)", curFreq, curVolt, curJth, hashrate1mGhs);
        } else {
            ESP_LOGI(TAG, "Revertendo para melhor ponto: %dMHz/%dmV (%.2f J/TH)", m_bestFreqMhz, m_bestVoltMv, m_bestJth);
            board->setTuningTarget(m_bestFreqMhz, m_bestVoltMv);
            m_state = State::LOCKED;
            m_lastTuneUs = nowUs;
            return;
        }
    } else {
        // Estado IDLE: registra baseline atual
        m_bestFreqMhz = curFreq;
        m_bestVoltMv = curVolt;
        m_bestJth = curJth;
        m_bestHashGhs = hashrate1mGhs;
    }

    // Só tenta otimizar mais se houver folga térmica e de Vin
    if (chipTempC > kSafeChipTempC || vrTempC > kSafeVrTempC || (vinV > 0.5f && vinV < kMinVinV)) {
        m_state = State::LOCKED;
        m_lastTuneUs = nowUs;
        return;
    }

    m_prevFreqMhz = curFreq;
    m_prevVoltMv = curVolt;
    m_prevJth = curJth;
    m_prevHashGhs = hashrate1mGhs;

    // Prioridade: reduzir coreVoltage em -25 mV para melhorar J/TH sem perder hashrate
    if (curVolt - kVoltStep >= kMinVoltMv) {
        int nextVolt = curVolt - kVoltStep;
        ESP_LOGI(TAG, "Testando undervolt: %dMHz/%dmV -> %dMHz/%dmV (atual %.2f J/TH)",
                 curFreq, curVolt, curFreq, nextVolt, curJth);
        board->setTuningTarget(curFreq, nextVolt);
        m_state = State::TESTING;
        m_lastTuneUs = nowUs;
        return;
    }

    // Já no mínimo de voltagem seguro: trava no ótimo atual
    m_state = State::LOCKED;
    m_lastTuneUs = nowUs;
}
