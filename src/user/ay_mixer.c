#include "ay_mixer.h"

static const uint16_t ay_levels[16] = {
    0, 836, 1212, 1773, 2610, 3822, 5591, 8192,
    12000, 17550, 25700, 37600, 55000, 65535, 65535, 65535
};

static uint32_t period(const zx_ay_mixer *mixer, unsigned int channel) {
    uint32_t value = mixer->registers[channel * 2] |
                     ((uint32_t)(mixer->registers[channel * 2 + 1] & 15u) << 8);
    return value ? value : 1u;
}

static uint32_t noise_period(const zx_ay_mixer *mixer) {
    uint32_t value = mixer->registers[6] & 31u;
    return value ? value : 1u;
}

static uint8_t envelope_level(const zx_ay_mixer *mixer) {
    uint8_t shape = mixer->registers[13] & 15u;
    uint32_t step = (mixer->envelope_phase >> 24) & 31u;
    uint8_t attack = (shape & 4u) != 0;
    uint8_t hold = (shape & 1u) != 0;
    uint8_t alternate = (shape & 2u) != 0;
    if (step >= 16u) {
        if (hold) return (alternate ? 0u : (attack ? 15u : 0u));
        step &= 15u;
        if (alternate) attack ^= (uint8_t)((mixer->envelope_phase >> 28) & 1u);
    }
    return attack ? (uint8_t)step : (uint8_t)(15u - step);
}

void zx_ay_mixer_init(zx_ay_mixer *mixer, uint32_t clock_hz,
                      uint32_t sample_rate) {
    *mixer = (zx_ay_mixer){0};
    mixer->clock_hz = clock_hz ? clock_hz : 1750000u;
    mixer->sample_rate = sample_rate ? sample_rate : 44100u;
    mixer->noise_lfsr = 0x1ffffu;
    mixer->registers[7] = 0xffu;
}

void zx_ay_mixer_write(zx_ay_mixer *mixer, uint8_t reg, uint8_t value) {
    static const uint8_t masks[16] = {
        0xff, 0x0f, 0xff, 0x0f, 0xff, 0x0f, 0x1f, 0xff,
        0x1f, 0x1f, 0x1f, 0xff, 0xff, 0x0f, 0xff, 0xff
    };
    if (reg >= 16u) return;
    mixer->registers[reg] = value & masks[reg];
    if (reg == 13u) mixer->envelope_phase = 0;
}

int16_t zx_ay_mixer_sample(zx_ay_mixer *mixer) {
    int32_t mixed = 0;
    uint32_t sample_rate = mixer->sample_rate;
    uint32_t noise_step = (uint32_t)(((uint64_t)mixer->clock_hz << 24) /
                                     (16u * noise_period(mixer) * sample_rate));
    mixer->noise_phase += noise_step;
    while (mixer->noise_phase >= (1u << 24)) {
        mixer->noise_phase -= 1u << 24;
        uint32_t feedback = (mixer->noise_lfsr ^ (mixer->noise_lfsr >> 3)) & 1u;
        mixer->noise_lfsr = (mixer->noise_lfsr >> 1) | (feedback << 16);
        mixer->noise_bit = (uint8_t)(mixer->noise_lfsr & 1u);
    }
    mixer->envelope_phase += (uint32_t)(((uint64_t)mixer->clock_hz << 24) /
                                        (256u * sample_rate));
    for (unsigned int channel = 0; channel < 3; ++channel) {
        uint32_t tone_step = (uint32_t)(((uint64_t)mixer->clock_hz << 24) /
                                        (16u * period(mixer, channel) * sample_rate));
        mixer->tone_phase[channel] += tone_step;
        /* The AY tone period TP is a square wave at clock/(16*TP).  The
         * 24-bit phase advances at that clock divider, so bit 23 (not bit 24)
         * is the square-wave output: two 2^23 crossings make one period. */
        uint8_t tone = (mixer->tone_phase[channel] & (1u << 23)) != 0;
        uint8_t amplitude = mixer->registers[8u + channel];
        uint8_t level = (amplitude & 16u) ? envelope_level(mixer) : (amplitude & 15u);
        uint8_t enabled = (uint8_t)(~mixer->registers[7] >> channel) & 1u;
        uint8_t noise_enabled = (uint8_t)(~mixer->registers[7] >> (channel + 3u)) & 1u;
        uint8_t gate = (enabled ? (tone != 0) : 1u) &
                      (noise_enabled ? mixer->noise_bit : 1u);
        if (gate) mixed += ay_levels[level];
        else mixed -= ay_levels[level];
    }
    if (mixed > 98302) mixed = 98302;
    if (mixed < -98302) mixed = -98302;
    return (int16_t)(mixed / 6);
}

void zx_ay_mixer_render(zx_ay_mixer *mixer, int16_t *samples, uint32_t count) {
    if (!mixer || !samples) return;
    for (uint32_t i = 0; i < count; ++i)
        samples[i] = zx_ay_mixer_sample(mixer);
}
