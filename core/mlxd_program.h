// mlxd — program data. A program is kept as the 1024-byte "prog_bin" image used inside .mnlgxdprog /
// .mnlgxdlib files, so loading and saving are lossless. Fields are read and written through the table below
// (offsets and value ranges of the published program format).
#pragma once
#include <array>
#include <cstdint>
#include <cstring>
#include <string>

namespace mlxd {

enum class FieldType : uint8_t { U8, U16 };

struct Field {
    const char* id;        // stable parameter id (also the host automation id)
    const char* name;      // display name
    uint16_t offset;
    FieldType type;
    int32_t min, max, def;
};

// The order of this enum is the order of kFields.
enum F : int {
    OCTAVE, PORTAMENTO, KEY_TRIG, VM_DEPTH, VM_TYPE,
    VCO1_WAVE, VCO1_OCT, VCO1_PITCH, VCO1_SHAPE,
    VCO2_WAVE, VCO2_OCT, VCO2_PITCH, VCO2_SHAPE,
    SYNC, RING, CROSS_MOD,
    MULTI_TYPE, SEL_NOISE, SEL_VPM, SEL_USER, SHAPE_NOISE, SHAPE_VPM, SHAPE_USER, SSHAPE_NOISE, SSHAPE_VPM, SSHAPE_USER,
    VCO1_LEVEL, VCO2_LEVEL, MULTI_LEVEL,
    CUTOFF, RESONANCE, DRIVE, KEYTRACK,
    AEG_A, AEG_D, AEG_S, AEG_R, EG_A, EG_D, EG_INT, EG_TARGET,
    LFO_WAVE, LFO_MODE, LFO_RATE, LFO_INT, LFO_TARGET,
    MOD_ON, MOD_TYPE, MOD_CHORUS, MOD_ENSEMBLE, MOD_PHASER, MOD_FLANGER, MOD_USER, MOD_TIME, MOD_DEPTH,
    DLY_ON, DLY_TYPE, DLY_TIME, DLY_DEPTH, REV_ON, REV_TYPE, REV_TIME, REV_DEPTH,
    BEND_UP, BEND_DOWN, JOY_PLUS_ASSIGN, JOY_PLUS_RANGE, JOY_MINUS_ASSIGN, JOY_MINUS_RANGE,
    MICRO_TUNING, SCALE_KEY, PROG_TUNING, LFO_KEY_SYNC, LFO_VOICE_SYNC, LFO_TARGET_OSC,
    CUTOFF_VEL, AMP_VEL, MULTI_OCT, MULTI_ROUTING, EG_LEGATO, PORTA_MODE, PORTA_BPM, PROG_LEVEL,
    VPM_P1, VPM_P2, VPM_P3, VPM_P4, VPM_P5, VPM_P6,
    USER_P1, USER_P2, USER_P3, USER_P4, USER_P5, USER_P6,
    PROG_TRANSPOSE, DLY_DRYWET, REV_DRYWET, AT_ASSIGN,
    SEQ_ACTIVE_STEPS, SEQ_BPM, SEQ_LENGTH, SEQ_RESOLUTION, SEQ_SWING, SEQ_GATE, SEQ_STEP_ON, SEQ_MOTION_ON,
    ARP_GATE, ARP_RATE,
    kNumFields
};

inline const Field* fields() {
    static const Field f[kNumFields] = {
        {"octave", "Octave", 16, FieldType::U8, 0, 4, 2},
        {"portamento", "Portamento", 17, FieldType::U8, 0, 127, 0},
        {"key_trig", "Key Trig", 18, FieldType::U8, 0, 1, 0},
        {"vm_depth", "Voice Mode Depth", 19, FieldType::U16, 0, 1023, 0},
        {"vm_type", "Voice Mode", 21, FieldType::U8, 0, 4, 4},
        {"vco1_wave", "VCO1 Wave", 22, FieldType::U8, 0, 2, 2},
        {"vco1_oct", "VCO1 Octave", 23, FieldType::U8, 0, 3, 1},
        {"vco1_pitch", "VCO1 Pitch", 24, FieldType::U16, 0, 1023, 512},
        {"vco1_shape", "VCO1 Shape", 26, FieldType::U16, 0, 1023, 0},
        {"vco2_wave", "VCO2 Wave", 28, FieldType::U8, 0, 2, 2},
        {"vco2_oct", "VCO2 Octave", 29, FieldType::U8, 0, 3, 1},
        {"vco2_pitch", "VCO2 Pitch", 30, FieldType::U16, 0, 1023, 512},
        {"vco2_shape", "VCO2 Shape", 32, FieldType::U16, 0, 1023, 0},
        {"sync", "Sync", 34, FieldType::U8, 0, 1, 0},
        {"ring", "Ring", 35, FieldType::U8, 0, 1, 0},
        {"cross_mod", "Cross Mod Depth", 36, FieldType::U16, 0, 1023, 0},
        {"multi_type", "Multi Type", 38, FieldType::U8, 0, 2, 0},
        {"sel_noise", "Noise Type", 39, FieldType::U8, 0, 3, 0},
        {"sel_vpm", "VPM Type", 40, FieldType::U8, 0, 15, 0},
        {"sel_user", "User Osc", 41, FieldType::U8, 0, 15, 0},
        {"shape_noise", "Noise Shape", 42, FieldType::U16, 0, 1023, 0},
        {"shape_vpm", "VPM Shape", 44, FieldType::U16, 0, 1023, 0},
        {"shape_user", "User Shape", 46, FieldType::U16, 0, 1023, 0},
        {"sshape_noise", "Noise Shift Shape", 48, FieldType::U16, 0, 1023, 0},
        {"sshape_vpm", "VPM Shift Shape", 50, FieldType::U16, 0, 1023, 0},
        {"sshape_user", "User Shift Shape", 52, FieldType::U16, 0, 1023, 0},
        {"vco1_level", "VCO1 Level", 54, FieldType::U16, 0, 1023, 1023},
        {"vco2_level", "VCO2 Level", 56, FieldType::U16, 0, 1023, 0},
        {"multi_level", "Multi Level", 58, FieldType::U16, 0, 1023, 0},
        {"cutoff", "Cutoff", 60, FieldType::U16, 0, 1023, 1023},
        {"resonance", "Resonance", 62, FieldType::U16, 0, 1023, 0},
        {"drive", "Drive", 64, FieldType::U8, 0, 2, 0},
        {"keytrack", "Key Track", 65, FieldType::U8, 0, 2, 0},
        {"aeg_a", "Amp EG Attack", 66, FieldType::U16, 0, 1023, 0},
        {"aeg_d", "Amp EG Decay", 68, FieldType::U16, 0, 1023, 512},
        {"aeg_s", "Amp EG Sustain", 70, FieldType::U16, 0, 1023, 1023},
        {"aeg_r", "Amp EG Release", 72, FieldType::U16, 0, 1023, 256},
        {"eg_a", "EG Attack", 74, FieldType::U16, 0, 1023, 0},
        {"eg_d", "EG Decay", 76, FieldType::U16, 0, 1023, 512},
        {"eg_int", "EG Int", 78, FieldType::U16, 0, 1023, 512},
        {"eg_target", "EG Target", 80, FieldType::U8, 0, 2, 0},
        {"lfo_wave", "LFO Wave", 81, FieldType::U8, 0, 2, 1},
        {"lfo_mode", "LFO Mode", 82, FieldType::U8, 0, 2, 1},
        {"lfo_rate", "LFO Rate", 83, FieldType::U16, 0, 1023, 512},
        {"lfo_int", "LFO Int", 85, FieldType::U16, 0, 1023, 512},
        {"lfo_target", "LFO Target", 87, FieldType::U8, 0, 2, 2},
        {"mod_on", "Mod FX On", 88, FieldType::U8, 0, 1, 0},
        {"mod_type", "Mod FX Type", 89, FieldType::U8, 1, 5, 1},
        {"mod_chorus", "Chorus Type", 90, FieldType::U8, 0, 7, 0},
        {"mod_ensemble", "Ensemble Type", 91, FieldType::U8, 0, 2, 0},
        {"mod_phaser", "Phaser Type", 92, FieldType::U8, 0, 7, 0},
        {"mod_flanger", "Flanger Type", 93, FieldType::U8, 0, 7, 0},
        {"mod_user", "User Mod FX", 94, FieldType::U8, 0, 15, 0},
        {"mod_time", "Mod FX Time", 95, FieldType::U16, 0, 1023, 512},
        {"mod_depth", "Mod FX Depth", 97, FieldType::U16, 0, 1023, 512},
        {"dly_on", "Delay On", 99, FieldType::U8, 0, 1, 0},
        {"dly_type", "Delay Type", 100, FieldType::U8, 0, 19, 0},
        {"dly_time", "Delay Time", 101, FieldType::U16, 0, 1023, 512},
        {"dly_depth", "Delay Depth", 103, FieldType::U16, 0, 1023, 512},
        {"rev_on", "Reverb On", 105, FieldType::U8, 0, 1, 0},
        {"rev_type", "Reverb Type", 106, FieldType::U8, 0, 17, 0},
        {"rev_time", "Reverb Time", 107, FieldType::U16, 0, 1023, 512},
        {"rev_depth", "Reverb Depth", 109, FieldType::U16, 0, 1023, 512},
        {"bend_up", "Bend Range +", 111, FieldType::U8, 0, 12, 2},
        {"bend_down", "Bend Range -", 112, FieldType::U8, 0, 12, 2},
        {"joy_plus_assign", "Joystick +Y Assign", 113, FieldType::U8, 0, 28, 12},
        {"joy_plus_range", "Joystick +Y Range", 114, FieldType::U8, 0, 200, 200},
        {"joy_minus_assign", "Joystick -Y Assign", 115, FieldType::U8, 0, 28, 22},
        {"joy_minus_range", "Joystick -Y Range", 116, FieldType::U8, 0, 200, 200},
        {"micro_tuning", "Micro Tuning", 122, FieldType::U8, 0, 139, 0},
        {"scale_key", "Scale Key", 123, FieldType::U8, 0, 24, 12},
        {"prog_tuning", "Program Tuning", 124, FieldType::U8, 0, 100, 50},
        {"lfo_key_sync", "LFO Key Sync", 125, FieldType::U8, 0, 1, 0},
        {"lfo_voice_sync", "LFO Voice Sync", 126, FieldType::U8, 0, 1, 0},
        {"lfo_target_osc", "LFO Target Osc", 127, FieldType::U8, 0, 3, 0},
        {"cutoff_vel", "Cutoff Velocity", 128, FieldType::U8, 0, 127, 0},
        {"amp_vel", "Amp Velocity", 129, FieldType::U8, 0, 127, 0},
        {"multi_oct", "Multi Octave", 130, FieldType::U8, 0, 3, 1},
        {"multi_routing", "Multi Routing", 131, FieldType::U8, 0, 1, 0},
        {"eg_legato", "EG Legato", 132, FieldType::U8, 0, 1, 0},
        {"porta_mode", "Portamento Mode", 133, FieldType::U8, 0, 1, 1},
        {"porta_bpm", "Portamento BPM Sync", 134, FieldType::U8, 0, 1, 0},
        {"prog_level", "Program Level", 135, FieldType::U8, 12, 132, 102},
        {"vpm_p1", "VPM Feedback", 136, FieldType::U8, 0, 200, 100},
        {"vpm_p2", "VPM Noise Depth", 137, FieldType::U8, 0, 200, 100},
        {"vpm_p3", "VPM Shape Mod Int", 138, FieldType::U8, 0, 200, 100},
        {"vpm_p4", "VPM Mod Attack", 139, FieldType::U8, 0, 200, 100},
        {"vpm_p5", "VPM Mod Decay", 140, FieldType::U8, 0, 200, 100},
        {"vpm_p6", "VPM Mod Key Track", 141, FieldType::U8, 0, 200, 100},
        {"user_p1", "User Param 1", 142, FieldType::U8, 0, 255, 0},
        {"user_p2", "User Param 2", 143, FieldType::U8, 0, 255, 0},
        {"user_p3", "User Param 3", 144, FieldType::U8, 0, 255, 0},
        {"user_p4", "User Param 4", 145, FieldType::U8, 0, 255, 0},
        {"user_p5", "User Param 5", 146, FieldType::U8, 0, 255, 0},
        {"user_p6", "User Param 6", 147, FieldType::U8, 0, 255, 0},
        {"prog_transpose", "Program Transpose", 150, FieldType::U8, 1, 25, 13},
        {"dly_drywet", "Delay Dry/Wet", 151, FieldType::U16, 0, 1024, 512},
        {"rev_drywet", "Reverb Dry/Wet", 153, FieldType::U16, 0, 1024, 512},
        {"at_assign", "Aftertouch Assign", 155, FieldType::U8, 0, 28, 0},
        {"seq_active_steps", "Active Steps", 162, FieldType::U16, 0, 65535, 65535},
        {"seq_bpm", "Tempo", 164, FieldType::U16, 100, 3000, 1200},
        {"seq_length", "Step Length", 166, FieldType::U8, 1, 16, 16},
        {"seq_resolution", "Step Resolution", 167, FieldType::U8, 0, 4, 0},
        {"seq_swing", "Swing", 168, FieldType::U8, 0, 150, 75},
        {"seq_gate", "Default Gate Time", 169, FieldType::U8, 0, 72, 54},
        {"seq_step_on", "Step On/Off", 170, FieldType::U16, 0, 65535, 65535},
        {"seq_motion_on", "Step Motion On/Off", 172, FieldType::U16, 0, 65535, 65535},
        {"arp_gate", "Arp Gate Time", 1022, FieldType::U8, 0, 72, 54},
        {"arp_rate", "Arp Rate", 1023, FieldType::U8, 0, 10, 5},
    };
    return f;
}

// sequencer layout
constexpr int kMotionSlotBase = 174;      // 4 slots x 2 bytes (motion on/smooth, parameter id)
constexpr int kMotionStepMaskBase = 182;  // 4 x u16
constexpr int kStepBase = 190;            // 16 steps x 52 bytes
constexpr int kStepSize = 52;

struct Program {
    std::array<uint8_t, 1024> raw{};

    Program() { setInit(); }

    int get(int f) const {
        const Field& d = fields()[f];
        int v = d.type == FieldType::U8 ? raw[d.offset] : (raw[d.offset] | (raw[d.offset + 1] << 8));
        return v;
    }
    int getClamped(int f) const {
        const Field& d = fields()[f];
        int v = get(f);
        return v < d.min ? d.min : v > d.max ? d.max : v;
    }
    void set(int f, int v) {
        const Field& d = fields()[f];
        if (v < d.min) v = d.min;
        if (v > d.max) v = d.max;
        if (d.type == FieldType::U8) raw[d.offset] = (uint8_t)v;
        else { raw[d.offset] = (uint8_t)(v & 0xFF); raw[d.offset + 1] = (uint8_t)((v >> 8) & 0xFF); }
    }

    std::string name() const {
        std::string s;
        for (int i = 4; i < 16 && raw[i]; i++) s += (char)raw[i];
        while (!s.empty() && s.back() == ' ') s.pop_back();
        return s;
    }
    void setName(const std::string& n) {
        for (int i = 0; i < 12; i++) raw[4 + i] = i < (int)n.size() ? (uint8_t)n[i] : 0;
    }

    void setInit() {
        raw.fill(0);
        std::memcpy(&raw[0], "PROG", 4);
        setName("Init Program");
        for (int f = 0; f < kNumFields; f++) set(f, fields()[f].def);
        set(MOD_TYPE, 1);
        std::memcpy(&raw[156], "PRED", 4);
        std::memcpy(&raw[160], "SQ", 2);
        // empty steps
        for (int s = 0; s < 16; s++) std::memset(&raw[kStepBase + s * kStepSize], 0, kStepSize);
        std::memcpy(&raw[1018], "\0\0\0\0", 4);
    }

    // a prog_bin read from a file: must start with PROG and be 1024 bytes (older 448-byte "og" format is rejected)
    bool fromBytes(const uint8_t* d, size_t n, std::string& err) {
        if (n < 1024) { err = "program data is " + std::to_string(n) + " bytes, expected 1024 (minilogue xd format)"; return false; }
        if (std::memcmp(d, "PROG", 4) != 0) { err = "program data does not start with PROG"; return false; }
        std::memcpy(raw.data(), d, 1024);
        return true;
    }

    // sequencer step access
    int stepNote(int step, int i) const { return raw[kStepBase + step * kStepSize + i]; }
    int stepVelocity(int step, int i) const { return raw[kStepBase + step * kStepSize + 8 + i]; }
    int stepGate(int step, int i) const { return raw[kStepBase + step * kStepSize + 16 + i]; }
    int motionParam(int slot) const { return raw[kMotionSlotBase + slot * 2 + 1]; }
    bool motionOn(int slot) const { return raw[kMotionSlotBase + slot * 2] & 1; }
    bool motionSmooth(int slot) const { return raw[kMotionSlotBase + slot * 2] & 2; }
    int motionStepMask(int slot) const { return raw[kMotionStepMaskBase + slot * 2] | (raw[kMotionStepMaskBase + slot * 2 + 1] << 8); }
    // motion value of a slot at a step (first of its data points), as a 10-bit value
    int motionValue(int step, int slot) const {
        const uint8_t* p = &raw[kStepBase + step * kStepSize + 24 + slot * 7];
        return (p[0] << 2) | (p[5] & 3);
    }
};

// ---- names shown on the panel display
inline const char* vpmName(int i) {
    static const char* n[16] = {"SIN1", "SIN2", "SIN3", "SIN4", "SAW1", "SAW2", "SQU1", "SQU2",
                                "FAT1", "FAT2", "AIR1", "AIR2", "DECAY1", "DECAY2", "CREEP", "THROAT"};
    return n[i & 15];
}
inline const char* noiseName(int i) { static const char* n[4] = {"HIGH", "LOW", "PEAK", "DECIM"}; return n[i & 3]; }
inline const char* modTypeName(int t) { static const char* n[6] = {"", "CHORUS", "ENSEMBLE", "PHASER", "FLANGER", "USER"}; return n[t < 0 || t > 5 ? 0 : t]; }
inline const char* modSubName(int type, int sub) {
    static const char* ch[8] = {"Stereo", "Light", "Deep", "Triphase", "Harmonic", "Mono", "Feedback", "Vibrato"};
    static const char* en[3] = {"Stereo", "Light", "Mono"};
    static const char* ph[8] = {"Stereo", "Fast", "Orange", "Small", "Small Reso", "Black", "Formant", "Twinkle"};
    static const char* fl[8] = {"Stereo", "Light", "Mono", "High Sweep", "Mid Sweep", "Pan Sweep", "Mono Sweep", "Triphase"};
    switch (type) {
    case 1: return ch[sub & 7];
    case 2: return en[sub % 3];
    case 3: return ph[sub & 7];
    case 4: return fl[sub & 7];
    default: return "";
    }
}
inline const char* delayName(int i) {
    static const char* n[12] = {"Stereo", "Mono", "Ping Pong", "Hipass", "Tape", "One Tap", "Stereo BPM", "Mono BPM",
                                "Ping BPM", "Hipass BPM", "Tape BPM", "Doubling"};
    return i < 12 ? n[i] : "User";
}
inline const char* reverbName(int i) {
    static const char* n[10] = {"Hall", "Smooth", "Arena", "Plate", "Room", "Early Ref", "Space", "Riser", "Submarine", "Horror"};
    return i < 10 ? n[i] : "User";
}

} // namespace mlxd
