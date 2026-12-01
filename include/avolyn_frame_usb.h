#pragma once
#include <ArduinoJson.h>
#include <mbedtls/base64.h>
#include <mbedtls/md.h>

#include "avolyn_frame_receiver.h"
#include "avolyn_preset_store.h"
#include "avolyn_usb_transport.h"

namespace avolyn {
  constexpr char FRAME_PROTOCOL[] = "avolyn-frame-v1";
  constexpr char FRAME_PROFILE[] = "waveshare-579-bw";
  constexpr char FRAME_FORMAT[] = "mono1-msb-white1";
  constexpr char PRESET_PROTOCOL[] = "avolyn-presets-v1";

  inline bool frameSha256(const uint8_t *data, size_t length, char *hex) {
    uint8_t digest[32];
    const auto *md = mbedtls_md_info_from_type(MBEDTLS_MD_SHA256);
    if (!md || mbedtls_md(md, data, length, digest) != 0) return false;
    constexpr char digits[] = "0123456789abcdef";
    for (size_t i = 0; i < 32; ++i) {
      hex[i * 2] = digits[digest[i] >> 4];
      hex[i * 2 + 1] = digits[digest[i] & 15];
    }
    hex[64] = 0;
    return true;
  }

  inline const char *frameText(JsonVariantConst value, size_t length) {
    if (!value.is<const char *>() || value.as<JsonString>().size() != length) return "";
    return value.as<const char *>();
  }

  inline bool frameDecode(JsonVariantConst value, uint8_t *bytes, size_t &length) {
    if (!value.is<const char *>()) return false;
    const JsonString text = value.as<JsonString>();
    if (!text.size() || text.size() > 684 || text.size() % 4) return false;
    if (mbedtls_base64_decode(bytes, FRAME_CHUNK_BYTES, &length, reinterpret_cast<const uint8_t *>(text.c_str()),
                              text.size()) != 0 ||
        !length || length > FRAME_CHUNK_BYTES)
      return false;
    uint8_t canonical[685];
    size_t encoded = 0;
    // Canonical encoding rejects whitespace, embedded NUL, bad padding and unused bits.
    return mbedtls_base64_encode(canonical, sizeof(canonical), &encoded, bytes, length) == 0 &&
           encoded == text.size() && std::memcmp(canonical, text.c_str(), encoded) == 0;
  }

  inline const char *activatePreset(PresetStore &store, FrameReceiver &frames, unsigned n, const char *expectedSha,
                                    bool remember = true) {
    if (frames.busy()) return "busy";
    if (!store.ready()) return "preset_storage_unavailable";
    if (n < 1 || n > 3 || !store.slot(n).occupied || !store.slot(n).valid) return "preset_not_available";
    if (!frameHex(expectedSha, 64) || std::strcmp(store.slot(n).sha256, expectedSha)) return "preset_changed";
    auto bytes = store.load(n);
    if (!bytes) return "preset_read_failed";
    if (remember) {
      const char *error = store.select(n, expectedSha);
      if (error) return error;
    }
    const auto &r = store.slot(n);
    return frames.installActive(std::move(bytes), r.frameId, r.sha256, n);
  }

  inline void presetList(JsonDocument &reply, const PresetStore &store) {
    auto list = reply["slots"].to<JsonArray>();
    for (unsigned n = 1; n <= 3; ++n) {
      const auto &r = store.slot(n);
      auto item = list.add<JsonObject>();
      item["slot"] = n;
      item["occupied"] = r.occupied;
      item["valid"] = r.valid;
      item["presetId"] = r.presetId;
      item["presetName"] = r.name;
      item["frameId"] = r.frameId;
      item["sha256"] = r.sha256;
    }
  }

  inline const char *restoreSavedPreset(PresetStore &store, FrameReceiver &frames) {
    if (!store.ready()) return "preset_storage_unavailable";
    unsigned selected = store.selectedSlot();
    if (!selected) return nullptr; // Explicitly no selection after deleting the selected preset.
    if (!store.slot(selected).valid) {
      selected = 0;
      for (unsigned n = 1; n <= 3; ++n)
        if (store.slot(n).valid) {
          selected = n;
          break;
        }
    }
    return selected ? activatePreset(store, frames, selected, store.slot(selected).sha256, false) : nullptr;
  }

  inline bool parseLayoutClock(JsonVariantConst value, LayoutClock &clock) {
    if (!value.is<JsonObjectConst>() || !value["unixTime"].is<uint32_t>() || !value["offset"].is<int>() ||
        !value["x"].is<uint16_t>() || !value["y"].is<uint16_t>() || !value["scale"].is<uint8_t>() ||
        !value["dateScale"].is<uint8_t>() || !value["format24"].is<bool>() || !value["dark"].is<bool>() ||
        !value["changes"].is<JsonArrayConst>())
      return false;
    clock.unixTime = value["unixTime"];
    int offset = value["offset"];
    if (clock.unixTime < 1577836800u || offset < -840 || offset > 840) return false;
    clock.offset = offset;
    clock.x = value["x"];
    clock.y = value["y"];
    clock.scale = value["scale"];
    clock.dateScale = value["dateScale"];
    clock.format24 = value["format24"];
    clock.dark = value["dark"];
    if (!clock.scale || clock.scale > 8 || clock.dateScale > 3 || clock.x + clock.width() > FRAME_WIDTH ||
        clock.y + clock.height() > FRAME_HEIGHT)
      return false;
    size_t n = 0;
    uint32_t last = clock.unixTime;
    for (JsonVariantConst c : value["changes"].as<JsonArrayConst>()) {
      if (n >= 4 || !c.is<JsonArrayConst>() || c.size() != 2 || !c[0].is<uint32_t>() || !c[1].is<int>()) return false;
      uint32_t at = c[0];
      int next = c[1];
      if (at <= last || next < -840 || next > 840) return false;
      clock.changes[n].unixTime = at;
      clock.changes[n++].offset = next;
      last = at;
    }
    return true;
  }

  inline bool handleFrameUsb(const JsonDocument &command, FrameReceiver &frames, uint32_t now, JsonDocument &reply,
                             size_t usbRxBufferBytes, PresetStore *presets = nullptr, bool lanTransport = false) {
    const char *name = command["cmd"] | "";
    if (std::strncmp(name, "FRAME_", 6) != 0 && std::strncmp(name, "PRESET_", 7) != 0) return false;
    frames.expire(now);
    const char *requestId = frameText(command["requestId"], 32);
    const char *id = frameText(command["transferId"], 32);
    const char *error = nullptr;
    if (command["cmd"].as<JsonString>().size() != std::strlen(name)) {
      error = "invalid_command";
    } else if (!frameHex(requestId, 32)) {
      error = "invalid_request";
    } else if (std::strcmp(name, "FRAME_CAPS") == 0) {
      reply["protocol"] = FRAME_PROTOCOL;
      reply["profile"] = FRAME_PROFILE;
      reply["width"] = FRAME_WIDTH;
      reply["height"] = FRAME_HEIGHT;
      reply["stride"] = FRAME_STRIDE;
      reply["pixelFormat"] = FRAME_FORMAT;
      reply["maxFrameBytes"] = FRAME_BYTES;
      reply["maxChunkBytes"] = FRAME_CHUNK_BYTES;
      reply["storageSupported"] = lanTransport || usbFrameReceiveReady(usbRxBufferBytes);
      reply["usbRxBufferBytes"] = usbRxBufferBytes;
      reply["usbReceiveReady"] = usbFrameReceiveReady(usbRxBufferBytes);
      reply["persistent"] = false;
      reply["presetProtocol"] = PRESET_PROTOCOL;
      reply["maxPresets"] = PRESET_SLOTS;
      reply["presetStorageReady"] = presets && presets->ready();
      reply["minRefreshIntervalMs"] = 180000;
    } else if (std::strcmp(name, "FRAME_BEGIN") == 0 && !lanTransport && !usbFrameReceiveReady(usbRxBufferBytes)) {
      error = "usb_transport_not_ready";
    } else if (std::strcmp(name, "FRAME_BEGIN") == 0) {
      PresetTarget target;
      if (!command["slot"].isNull()) {
        const JsonString title = command["presetName"].as<JsonString>();
        if (!command["slot"].is<unsigned>() || command["slot"].as<unsigned>() < 1 ||
            command["slot"].as<unsigned>() > 3 ||
            std::strcmp(frameText(command["presetProtocol"], sizeof(PRESET_PROTOCOL) - 1), PRESET_PROTOCOL) ||
            !frameHex(frameText(command["presetId"], 32), 32) || !title.c_str() || title.size() < 1 ||
            title.size() > 64 || title.size() != std::strlen(title.c_str()) || !presetNameValid(title.c_str()))
          error = "invalid_preset";
        else if (!presets || !presets->ready())
          error = "preset_storage_unavailable";
        else {
          target.slot = command["slot"].as<unsigned>();
          std::memcpy(target.presetId, frameText(command["presetId"], 32), 33);
          std::memcpy(target.name, title.c_str(), title.size() + 1);
        }
      }
      if (!error && !command["clock"].isNull() && !parseLayoutClock(command["clock"], target.clock))
        error = "invalid_clock";
      if (!error && !command["liveSlot"].isNull()) {
        const auto live = command["liveSlot"];
        if (target.slot || !command["expectedSlot"].isNull() || !live["slot"].is<unsigned>() || !presets ||
            !presets->ready())
          error = "invalid_live_slot";
        else {
          const unsigned n = live["slot"].as<unsigned>();
          if (n < 1 || n > 3 || frames.activeSlot() != n || presets->selectedSlot() != n)
            error = "preset_changed";
          else {
            const auto &actual = presets->slot(n);
            if (!actual.occupied || !actual.valid || std::strcmp(actual.frameId, frameText(live["frameId"], 32)) ||
                std::strcmp(actual.sha256, frameText(live["sha256"], 64)))
              error = "preset_changed";
            else
              target.liveSlot = n;
          }
        }
      }
      if (!error && !command["expectedSlot"].isNull()) {
        const auto expected = command["expectedSlot"];
        if (!target.slot || !presets || !expected["occupied"].is<bool>())
          error = "invalid_expected_slot";
        else {
          const auto &actual = presets->slot(target.slot);
          if (actual.occupied != expected["occupied"].as<bool>() ||
              (actual.occupied && (std::strcmp(actual.frameId, frameText(expected["frameId"], 32)) ||
                                   std::strcmp(actual.sha256, frameText(expected["sha256"], 64)))))
            error = "preset_changed";
        }
      }
      if (!error) {
        if (!command["width"].is<unsigned>() || command["width"].as<unsigned>() != FRAME_WIDTH ||
            !command["height"].is<unsigned>() || command["height"].as<unsigned>() != FRAME_HEIGHT ||
            !command["stride"].is<unsigned>() || command["stride"].as<unsigned>() != FRAME_STRIDE ||
            !command["bytes"].is<unsigned>() || command["bytes"].as<unsigned>() != FRAME_BYTES ||
            std::strcmp(frameText(command["profile"], sizeof(FRAME_PROFILE) - 1), FRAME_PROFILE) ||
            std::strcmp(frameText(command["pixelFormat"], sizeof(FRAME_FORMAT) - 1), FRAME_FORMAT))
          error = "invalid_manifest";
        else
          error = frames.begin(id, frameText(command["sha256"], 64), now, target);
      }
    } else if (std::strcmp(name, "FRAME_CHUNK") == 0) {
      uint8_t bytes[FRAME_CHUNK_BYTES];
      size_t length = 0;
      if (!command["offset"].is<unsigned>() || !frameDecode(command["data"], bytes, length))
        error = "invalid_chunk";
      else
        error = frames.chunk(id, command["offset"].as<unsigned>(), bytes, length, now);
    } else if (std::strcmp(name, "FRAME_COMMIT") == 0) {
      error = frames.commit(id, now);
    } else if (std::strcmp(name, "FRAME_CANCEL") == 0) {
      error = frames.cancel(id);
    } else if (std::strcmp(name, "PRESET_LIST") == 0) {
      if (!presets || !presets->ready())
        error = "preset_storage_unavailable";
      else
        presetList(reply, *presets);
    } else if (std::strcmp(name, "PRESET_DELETE") == 0) {
      if (!command["slot"].is<unsigned>())
        error = "invalid_preset";
      else if (!presets)
        error = "preset_storage_unavailable";
      else if (frames.busy())
        error = "busy";
      else {
        const unsigned n = command["slot"].as<unsigned>();
        error = presets->erase(n, frameText(command["frameId"], 32), frameText(command["sha256"], 64));
        if (!error && frames.activeSlot() == n) frames.clearActive();
      }
      if (!error) {
        reply["deletedPresetSlot"] = command["slot"];
        reply["deletionPersistent"] = true;
        presetList(reply, *presets);
      }
    } else if (std::strcmp(name, "PRESET_SELECT") == 0) {
      if (!command["slot"].is<unsigned>())
        error = "invalid_preset";
      else if (!presets)
        error = "preset_storage_unavailable";
      else
        error = activatePreset(*presets, frames, command["slot"].as<unsigned>(), frameText(command["sha256"], 64));
      if (!error) presetList(reply, *presets);
    } else if (std::strcmp(name, "FRAME_STATUS") != 0) {
      error = "unsupported_command";
    }
    reply["type"] = "FRAME_REPLY";
    reply["cmd"] = command["cmd"];
    reply["requestId"] = requestId;
    reply["ok"] = error == nullptr;
    if (error) reply["error"] = error;
    reply["nextOffset"] = frames.nextOffset();
    reply["receivingTransferId"] = frames.receivingId();
    reply["acceptedFrameId"] = frames.acceptedId();
    reply["sha256"] = frames.acceptedDigest();
    if (std::strncmp(name, "PRESET_", 7) == 0) {
      reply["presetProtocol"] = PRESET_PROTOCOL;
      reply["maxPresets"] = PRESET_SLOTS;
      reply["presetStorageReady"] = presets && presets->ready();
    }
    reply["activePresetSlot"] = frames.activeSlot();
    reply["liveFrameSupported"] = true;
    reply["liveFrameActive"] = frames.live();
    reply["selectedPresetSlot"] = presets ? presets->selectedSlot() : 0;
    if (!error && (std::strcmp(name, "FRAME_COMMIT") == 0 || std::strcmp(name, "PRESET_SELECT") == 0 ||
                   std::strcmp(name, "FRAME_STATUS") == 0)) {
      reply["persistent"] = frames.activeSlot() > 0 && !frames.live();
      if (frames.activeSlot() && presets) reply["storedFrameId"] = presets->slot(frames.activeSlot()).frameId;
    }
    reply["displaySupported"] = false;
    reply["displayRefreshedFrameId"] = "";
    return true;
  }
} // namespace avolyn
