#include "lagcomp/history.h"

#include <algorithm>

namespace hbf::lagcomp {

namespace {

constexpr int kEfNoInterp = 8;

}  // namespace

void SentFrameHistory::Reset() {
  ring_.fill({});
}

void SentFrameHistory::Record(uint32_t out_seq, double sent_time) {
  SentFrame& slot = ring_[out_seq & kHistoryMask];
  slot.out_seq = out_seq;
  slot.sent_time = sent_time;
  slot.valid = true;
}

const SentFrame* SentFrameHistory::FindBySequence(uint32_t out_seq) const {
  const SentFrame& slot = ring_[out_seq & kHistoryMask];
  if (slot.valid && slot.out_seq == out_seq) {
    return &slot;
  }
  return nullptr;
}

void PlayerHistoryBuffer::Reset() {
  ring_.fill({});
}

void PlayerHistoryBuffer::Record(uint32_t out_seq, double sent_time,
                                 const EntitySnapshot& snapshot) {
  EntitySnapshot& slot = ring_[out_seq & kHistoryMask];
  slot = snapshot;
  slot.out_seq = out_seq;
  slot.sent_time = sent_time;
  slot.valid = true;
}

const EntitySnapshot* PlayerHistoryBuffer::FindBySequence(uint32_t out_seq) const {
  const EntitySnapshot& slot = ring_[out_seq & kHistoryMask];
  if (slot.valid && slot.out_seq == out_seq) {
    return &slot;
  }
  return nullptr;
}

bool PlayerHistoryBuffer::Sample(uint32_t latest_out_seq, double target_time,
                                 EntitySnapshot* out_snapshot, float* out_frac,
                                 const SentFrameHistory* sent_frames, float* out_older_yaw) const {
  if (!out_snapshot) {
    return false;
  }

  const EntitySnapshot* older = nullptr;
  const EntitySnapshot* newer = nullptr;
  bool has_prev_origin = false;
  studio::Vec3 prev_origin{};

  if (sent_frames) {
    const SentFrame* older_frame = nullptr;
    const SentFrame* newer_frame = nullptr;

    for (size_t i = 0; i < kHistoryBackup; ++i) {
      const uint32_t seq = latest_out_seq - static_cast<uint32_t>(i);
      const SentFrame* frame = sent_frames->FindBySequence(seq);
      if (!frame) {
        continue;
      }

      if (const EntitySnapshot* cand = FindBySequence(seq)) {
        if (cand->health <= 0 || (cand->effects & kEfNoInterp) != 0) {
          return false;
        }
        if (has_prev_origin && IsTeleportDistance(cand->origin, prev_origin)) {
          return false;
        }
        prev_origin = cand->origin;
        has_prev_origin = true;
      }

      if (frame->sent_time <= target_time) {
        older_frame = frame;
        break;
      }
      newer_frame = frame;
    }

    if (!older_frame || target_time - older_frame->sent_time > 1.0) {
      return false;
    }

    older = FindBySequence(older_frame->out_seq);
    if (!older) {
      return false;
    }

    newer = newer_frame ? FindBySequence(newer_frame->out_seq) : nullptr;
  } else {
    for (size_t i = 0; i < kHistoryBackup; ++i) {
      const uint32_t seq = latest_out_seq - static_cast<uint32_t>(i);
      const EntitySnapshot& cand = ring_[seq & kHistoryMask];
      if (!cand.valid || cand.out_seq != seq) {
        continue;
      }

      if (cand.health <= 0 || (cand.effects & kEfNoInterp) != 0) {
        return false;
      }
      if (has_prev_origin && IsTeleportDistance(cand.origin, prev_origin)) {
        return false;
      }
      prev_origin = cand.origin;
      has_prev_origin = true;

      if (cand.sent_time <= target_time) {
        older = &cand;
        break;
      }
      newer = &cand;
    }

    if (!older) {
      return false;
    }

    // Reject stale history (> 1.0s gap).
    if (target_time - older->sent_time > 1.0) {
      return false;
    }
  }

  if (out_older_yaw) {
    *out_older_yaw = older->angles[studio::kYaw];
  }

  if (!newer) {
    *out_snapshot = *older;
    if (out_frac) {
      *out_frac = 0.0f;
    }
    return true;
  }

  const double dt = newer->sent_time - older->sent_time;
  float frac = 0.0f;
  if (dt > 0.0) {
    frac = static_cast<float>((target_time - older->sent_time) / dt);
    frac = std::clamp(frac, 0.0f, 1.0f);
  }

  // Start from the snapshot closer in time for discrete animation/hull state,
  // while smoothly interpolating continuous transforms (origin & angles).
  const EntitySnapshot& discrete_src = (frac >= 0.5f) ? *newer : *older;
  *out_snapshot = discrete_src;

  const studio::Vec3 delta = newer->origin - older->origin;
  out_snapshot->origin = studio::VectorMA(older->origin, frac, delta);
  // Interpolate angles along the shortest arc.
  out_snapshot->angles = studio::InterpolateAngles(older->angles, newer->angles, frac);
  out_snapshot->sent_time = target_time;
  const float interp_server_time = static_cast<float>(
      older->server_time + static_cast<double>(frac) * (newer->server_time - older->server_time));
  out_snapshot->server_time = static_cast<double>(interp_server_time);

  if (out_frac) {
    *out_frac = frac;
  }
  return true;
}

double ComputeUnlagTargetTime(double realtime, float latency, float sv_maxunlag, int cmd_lerp_msec,
                              double next_message_interval, float sv_unlagpush,
                              float client_ex_interp) {
  if (latency > 1.5f) {
    latency = 1.5f;
  }
  if (latency < 0.0f) {
    latency = 0.0f;
  }

  if (sv_maxunlag > 0.0f && latency >= sv_maxunlag) {
    latency = sv_maxunlag;
  }

  float cl_interptime = 0.0f;
  if (client_ex_interp > 0.0f) {
    cl_interptime = std::clamp(client_ex_interp, 0.001f, 0.1f);
  } else {
    cl_interptime = static_cast<float>(cmd_lerp_msec) / 1000.0f;
    if (cl_interptime > 0.1f) {
      cl_interptime = 0.1f;
    }
    if (cl_interptime < 0.0f) {
      cl_interptime = 0.0f;
    }
    if (next_message_interval > static_cast<double>(cl_interptime)) {
      cl_interptime = static_cast<float>(next_message_interval);
    }
  }

  double target_time = realtime - static_cast<double>(latency) -
                       static_cast<double>(cl_interptime) + static_cast<double>(sv_unlagpush);
  if (target_time > realtime) {
    target_time = realtime;
  }
  return target_time;
}

}  // namespace hbf::lagcomp
