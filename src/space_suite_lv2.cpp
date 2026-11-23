// Space Suite — LV2 plugin
// SPDX-License-Identifier: GPL-3.0-or-later
//
// Control ports mirror the CLAP parameter ids: port = kPortFirstParam + ParamId.

#include <lv2/atom/atom.h>
#include <lv2/atom/util.h>
#include <lv2/core/lv2.h>
#include <lv2/state/state.h>
#include <lv2/time/time.h>
#include <lv2/urid/urid.h>

#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <memory>
#include <thread>
#include <vector>

#include "dsp/engine.hpp"
#include "insert_peer.hpp"
#include "params.hpp"
#include "value_text.hpp"

namespace {

constexpr const char* kPluginUri = "https://github.com/tylorismusic-commits/space-suite";
constexpr const char* kStateUri =
    "https://github.com/tylorismusic-commits/space-suite#insert";

enum Port : uint32_t {
  PORT_AUDIO_IN_L = 0,
  PORT_AUDIO_IN_R = 1,
  PORT_AUDIO_OUT_L = 2,
  PORT_AUDIO_OUT_R = 3,
  PORT_FIRST_PARAM = 4,
  PORT_IN_PEAK_L = PORT_FIRST_PARAM + space::P_COUNT,
  PORT_IN_PEAK_R,
  PORT_OUT_PEAK_L,
  PORT_OUT_PEAK_R,
  PORT_IN_PEAK,
  PORT_OUT_PEAK,
  PORT_LATENCY,
  PORT_HOST_BPM,
  PORT_HOST_TEMPO,
  PORT_TIME,
  PORT_COUNT
};

struct Plugin {
  float sampleRate = 48000.0f;
  float lastPort[space::P_COUNT] = {};
  bool portsSeen = false;
  space::Shared shared;
  space::Engine engine;
  space::Meters meters;
  std::unique_ptr<float*[]> ports;

  float* audioInL = nullptr;
  float* audioInR = nullptr;
  float* audioOutL = nullptr;
  float* audioOutR = nullptr;
  float* inPeakL = nullptr;
  float* inPeakR = nullptr;
  float* outPeakL = nullptr;
  float* outPeakR = nullptr;
  float* inPeak = nullptr;
  float* outPeak = nullptr;
  float* latency = nullptr;
  float* hostBpmPort = nullptr;
  float* hostTempoPort = nullptr;
  const LV2_Atom_Sequence* timePort = nullptr;
  const LV2_URID_Map* map = nullptr;
  LV2_URID uridPosition = 0;
  LV2_URID uridBpm = 0;
  LV2_URID uridFloat = 0;
  float hostBpm = 120.0f;
  bool hostTempo = false;

  // Insert peer (protocol v4).
  suite::peer::Client peer;
  bool peerRegistered = false;
  std::thread peerThread;
  std::atomic<bool> peerRun{false};
  std::atomic<uint32_t> linkBus{0};
  std::atomic<uint32_t> linkChannel{0};
  std::atomic<uint32_t> linkSlot{0};
  uint32_t chunkType = 0;
  uint32_t stateKey = 0;
  bool restored = false;
};

LV2_Handle instantiate(const LV2_Descriptor*, double rate, const char*,
                       const LV2_Feature* const* features) {
  auto* p = new Plugin();
  p->sampleRate = static_cast<float>(rate);
  for (const LV2_Feature* const* f = features; f && *f; ++f) {
    if (!std::strcmp((*f)->URI, LV2_URID__map) && (*f)->data) {
      p->map = static_cast<const LV2_URID_Map*>(static_cast<const void*>((*f)->data));
    }
  }
  if (p->map) {
    p->uridPosition = p->map->map(p->map->handle, LV2_TIME__Position);
    p->uridBpm = p->map->map(p->map->handle, LV2_TIME__beatsPerMinute);
    p->uridFloat = p->map->map(p->map->handle, LV2_ATOM__Float);
    p->chunkType = p->map->map(p->map->handle, LV2_ATOM__Chunk);
    p->stateKey = p->map->map(p->map->handle, kStateUri);
  }
  p->engine.prepare(p->sampleRate);
  p->engine.setControls(space::controlsFrom(p->shared), 0.0f, false);
  return p;
}

void connectPort(LV2_Handle handle, uint32_t port, void* data) {
  auto* p = static_cast<Plugin*>(handle);
  switch (port) {
    case PORT_AUDIO_IN_L: p->audioInL = static_cast<float*>(data); break;
    case PORT_AUDIO_IN_R: p->audioInR = static_cast<float*>(data); break;
    case PORT_AUDIO_OUT_L: p->audioOutL = static_cast<float*>(data); break;
    case PORT_AUDIO_OUT_R: p->audioOutR = static_cast<float*>(data); break;
    case PORT_IN_PEAK_L: p->inPeakL = static_cast<float*>(data); break;
    case PORT_IN_PEAK_R: p->inPeakR = static_cast<float*>(data); break;
    case PORT_OUT_PEAK_L: p->outPeakL = static_cast<float*>(data); break;
    case PORT_OUT_PEAK_R: p->outPeakR = static_cast<float*>(data); break;
    case PORT_IN_PEAK: p->inPeak = static_cast<float*>(data); break;
    case PORT_OUT_PEAK: p->outPeak = static_cast<float*>(data); break;
    case PORT_LATENCY: p->latency = static_cast<float*>(data); break;
    case PORT_HOST_BPM: p->hostBpmPort = static_cast<float*>(data); break;
    case PORT_HOST_TEMPO: p->hostTempoPort = static_cast<float*>(data); break;
    case PORT_TIME:
      p->timePort = static_cast<const LV2_Atom_Sequence*>(data);
      break;
    default:
      if (!p->ports) {
        p->ports = std::make_unique<float*[]>(PORT_COUNT);
        std::memset(p->ports.get(), 0, sizeof(float*) * PORT_COUNT);
      }
      if (port < PORT_COUNT) p->ports[port] = static_cast<float*>(data);
      break;
  }
}

void activate(LV2_Handle handle) {
  auto* p = static_cast<Plugin*>(handle);
  p->engine.reset();
  if (p->latency) *p->latency = 0.0f;
  if (!p->peerRegistered &&
      p->peer.registerSlot(0, "Space Suite", space::P_COUNT,
                           suite::peer::kKindInsert, space::P_POWER) >= 0) {
    p->peerRegistered = true;
    suite::peer::ParamMeta meta[space::P_COUNT];
    space::fillParamMeta(meta, space::P_COUNT);
    p->peer.publishMeta(meta, space::P_COUNT);
    p->peer.setShortName("SPAC");
    p->peer.publishLink(p->linkBus.load(std::memory_order_relaxed),
                        p->linkChannel.load(std::memory_order_relaxed),
                        p->linkSlot.load(std::memory_order_relaxed));
    p->peerRun.store(true, std::memory_order_relaxed);
    p->peerThread = std::thread([p] {
      while (p->peerRun.load(std::memory_order_relaxed)) {
        if (p->peerRegistered) {
          for (uint32_t i = 0; i < space::P_COUNT; ++i) {
            double v = 0.0;
            if (p->peer.takeRemote(static_cast<int>(i), &v) &&
                std::fabs(v - p->shared.get(i)) > 1e-12) {
              p->shared.set(i, v);
            }
          }
          suite::peer::LinkInfo link;
          if (p->peer.takeRemoteLink(&link)) {
            p->linkBus.store(link.bus, std::memory_order_relaxed);
            p->linkChannel.store(link.channel, std::memory_order_relaxed);
            p->linkSlot.store(link.slot, std::memory_order_relaxed);
          }
          for (uint32_t i = 0; i < space::P_COUNT; ++i) {
            p->peer.publish(static_cast<int>(i), p->shared.get(i));
            const std::string text =
                space::formatParamValue(p->shared, i, p->shared.get(i));
            p->peer.publishText(static_cast<int>(i), text.c_str());
          }
          p->peer.beat();
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(40));
      }
    });
  }
}

void deactivate(LV2_Handle handle) {
  auto* p = static_cast<Plugin*>(handle);
  if (p->peerRun.exchange(false) && p->peerThread.joinable()) {
    p->peerThread.join();
  }
  if (p->peerRegistered) {
    p->peer.unregisterSlot();
    p->peerRegistered = false;
  }
}

void updateTempo(Plugin* p) {
  if (!p->timePort || !p->uridPosition || !p->uridBpm) return;
  auto* seq = const_cast<LV2_Atom_Sequence*>(p->timePort);
  LV2_ATOM_SEQUENCE_FOREACH(seq, ev) {
    if (ev->body.type != p->uridPosition) continue;
    const auto* obj = reinterpret_cast<const LV2_Atom_Object*>(&ev->body);
    const LV2_Atom* bpmAtom = nullptr;
    LV2_Atom_Object_Query query[] = {
        {p->uridBpm, &bpmAtom},
        LV2_ATOM_OBJECT_QUERY_END,
    };
    lv2_atom_object_query(obj, query);
    if (bpmAtom && bpmAtom->type == p->uridFloat &&
        bpmAtom->size == sizeof(float)) {
      const float bpm = reinterpret_cast<const LV2_Atom_Float*>(bpmAtom)->body;
      if (std::isfinite(bpm) && bpm > 1.0f) {
        p->hostBpm = bpm;
        p->hostTempo = true;
      }
    }
  }
}

void run(LV2_Handle handle, uint32_t frames) {
  auto* p = static_cast<Plugin*>(handle);
  if (!p->audioInL || !p->audioOutL) return;
  if (!p->audioInR) p->audioInR = p->audioInL;
  if (!p->audioOutR) p->audioOutR = p->audioOutL;

  if (p->ports) {
    if (p->restored) {
      for (uint32_t i = 0; i < space::P_COUNT; ++i) {
        float* v = p->ports[PORT_FIRST_PARAM + i];
        if (v) p->lastPort[i] = *v;
      }
      p->restored = false;
    } else {
      for (uint32_t i = 0; i < space::P_COUNT; ++i) {
        float* v = p->ports[PORT_FIRST_PARAM + i];
        if (!v) continue;
        if (!p->portsSeen || *v != p->lastPort[i]) {
          p->shared.setFromHost(i, static_cast<double>(*v));
          p->lastPort[i] = *v;
        }
      }
    }
    p->portsSeen = true;
  }

  updateTempo(p);
  if (p->hostBpmPort) *p->hostBpmPort = p->hostBpm;
  if (p->hostTempoPort) *p->hostTempoPort = p->hostTempo ? 1.0f : 0.0f;
  p->shared.hostBpm.store(p->hostBpm, std::memory_order_relaxed);
  p->shared.hostTempo.store(p->hostTempo, std::memory_order_relaxed);
  p->engine.setControls(space::controlsFrom(p->shared), p->hostBpm,
                        p->hostTempo);

  if (p->audioOutL != p->audioInL) {
    std::memcpy(p->audioOutL, p->audioInL, frames * sizeof(float));
  }
  if (p->audioOutR != p->audioInR) {
    std::memcpy(p->audioOutR, p->audioInR, frames * sizeof(float));
  }

  p->engine.process(p->audioOutL, p->audioOutR, static_cast<int>(frames),
                    p->meters);

  if (p->inPeakL) *p->inPeakL = p->meters.inPeakLDb;
  if (p->inPeakR) *p->inPeakR = p->meters.inPeakRDb;
  if (p->outPeakL) *p->outPeakL = p->meters.outPeakLDb;
  if (p->outPeakR) *p->outPeakR = p->meters.outPeakRDb;
  if (p->inPeak) *p->inPeak = p->meters.inPeakDb;
  if (p->outPeak) *p->outPeak = p->meters.outPeakDb;
  if (p->latency) *p->latency = 0.0f;
}

void cleanup(LV2_Handle handle) {
  auto* p = static_cast<Plugin*>(handle);
  if (p->peerRun.exchange(false) && p->peerThread.joinable()) {
    p->peerThread.join();
  }
  delete p;
}

// --------------------------------------------------------------- LV2 state

constexpr uint32_t kStateMagic = 0x49504d53;  // SPMI
constexpr uint32_t kStateVersion = 1;

LV2_State_Status stateSave(LV2_Handle handle, LV2_State_Store_Function store,
                           LV2_State_Handle storeHandle, uint32_t,
                           const LV2_Feature* const*) {
  auto* p = static_cast<Plugin*>(handle);
  if (!p->chunkType || !p->stateKey) return LV2_STATE_ERR_UNKNOWN;
  const uint32_t count = space::P_COUNT;
  std::vector<uint8_t> blob(12 + count * sizeof(double) + 3 * sizeof(uint32_t));
  std::memcpy(blob.data(), &kStateMagic, 4);
  std::memcpy(blob.data() + 4, &kStateVersion, 4);
  std::memcpy(blob.data() + 8, &count, 4);
  size_t offset = 12;
  for (uint32_t i = 0; i < count; ++i) {
    const double v = p->shared.get(i);
    std::memcpy(blob.data() + offset, &v, sizeof(double));
    offset += sizeof(double);
  }
  const uint32_t link[3] = {p->linkBus.load(std::memory_order_relaxed),
                            p->linkChannel.load(std::memory_order_relaxed),
                            p->linkSlot.load(std::memory_order_relaxed)};
  std::memcpy(blob.data() + offset, link, sizeof(link));
  return store(storeHandle, p->stateKey, blob.data(), blob.size(),
               p->chunkType, LV2_STATE_IS_POD | LV2_STATE_IS_PORTABLE);
}

LV2_State_Status stateRestore(LV2_Handle handle,
                              LV2_State_Retrieve_Function retrieve,
                              LV2_State_Handle stateHandle, uint32_t,
                              const LV2_Feature* const*) {
  auto* p = static_cast<Plugin*>(handle);
  size_t size = 0;
  uint32_t type = 0;
  uint32_t flags = 0;
  const void* data = retrieve(stateHandle, p->stateKey, &size, &type, &flags);
  if (!data) return LV2_STATE_ERR_NO_PROPERTY;
  if (!p->chunkType || type != p->chunkType) return LV2_STATE_ERR_BAD_TYPE;
  const uint32_t count = space::P_COUNT;
  const size_t expected = 12 + count * sizeof(double) + 3 * sizeof(uint32_t);
  if (size != expected) return LV2_STATE_ERR_BAD_TYPE;
  const auto* bytes = static_cast<const uint8_t*>(data);
  uint32_t magic = 0, version = 0, stored = 0;
  std::memcpy(&magic, bytes, 4);
  std::memcpy(&version, bytes + 4, 4);
  std::memcpy(&stored, bytes + 8, 4);
  if (magic != kStateMagic || version != kStateVersion || stored != count) {
    return LV2_STATE_ERR_UNKNOWN;
  }
  size_t offset = 12;
  for (uint32_t i = 0; i < count; ++i) {
    double v = 0.0;
    std::memcpy(&v, bytes + offset, sizeof(double));
    offset += sizeof(double);
    p->shared.set(i, v);
  }
  uint32_t link[3] = {};
  std::memcpy(link, bytes + offset, sizeof(link));
  p->linkBus.store(link[0], std::memory_order_relaxed);
  p->linkChannel.store(link[1], std::memory_order_relaxed);
  p->linkSlot.store(link[2], std::memory_order_relaxed);
  p->restored = true;
  return LV2_STATE_SUCCESS;
}

const LV2_State_Interface kStateInterface = {stateSave, stateRestore};

const void* extensionData(const char* uri) {
  if (uri && !std::strcmp(uri, LV2_STATE__interface)) {
    return &kStateInterface;
  }
  return nullptr;
}

const LV2_Descriptor kDescriptor = {
    kPluginUri, instantiate, connectPort, activate, run, deactivate,
    cleanup, extensionData};

} // namespace

LV2_SYMBOL_EXPORT const LV2_Descriptor* lv2_descriptor(uint32_t index) {
  return index == 0 ? &kDescriptor : nullptr;
}
