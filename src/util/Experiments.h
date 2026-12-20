#pragma once

#include <CredentialIntegrity.h>

#include <cstddef>
#include <cstdint>
#include <string_view>

#ifdef SOVA_EXPERIMENTS
#include <HalDisplay.h>

#include "CrossPointSettings.h"
#include "CrossPointState.h"
#endif

// Test-only refresh shortcut (Settings > System > Experiments). It skips a HALF
// on the UC8179 panel and may leave a ghost of the previous image. Outside
// SOVA_EXPERIMENTS builds it is constant off.
namespace experiments {

// Bits 1, 2 and 8 are retired: stored settings may still carry them.
enum Toggle : uint8_t { FastWake = 4 };

#ifdef SOVA_EXPERIMENTS
inline bool on(const Toggle toggle) {
  return (SETTINGS.experiments & toggle) != 0 && display.getController() == HalDisplay::Controller::UC8179;
}
inline uint32_t sleepSerial() { return APP_STATE.sleepSerial; }
inline void nextSleep() { ++APP_STATE.sleepSerial; }
#else
constexpr bool on(Toggle) { return false; }
constexpr uint32_t sleepSerial() { return 0; }
inline void nextSleep() {}
#endif

// FastWake: trailer after the Quick Resume frame in sleep_frame.bin. The wake
// seeds the panel's old plane from the frame only when the trailer matches,
// including the serial of the sleep that wrote it (bumped before every sleep in
// the same state save that arms the wake).
struct FrameSeal {
  uint32_t magic;
  uint32_t size;
  uint32_t sleep;
  uint32_t crc;
};

inline constexpr uint32_t kFrameSealMagic = 0x31534653;

inline uint32_t frameCrc(const uint8_t* frame, const size_t size) {
  return credential_integrity::crc32(std::string_view(reinterpret_cast<const char*>(frame), size));
}

inline FrameSeal sealFrame(const uint8_t* frame, const uint32_t size, const uint32_t sleep) {
  return {kFrameSealMagic, size, sleep, frameCrc(frame, size)};
}

inline bool sealMatches(const FrameSeal& seal, const uint8_t* frame, const uint32_t size, const uint32_t sleep) {
  return seal.magic == kFrameSealMagic && seal.size == size && seal.sleep == sleep && seal.crc == frameCrc(frame, size);
}

}  // namespace experiments
