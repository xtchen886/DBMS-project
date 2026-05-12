#include "onebase/buffer/lru_k_replacer.h"
#include "onebase/common/exception.h"
#include <algorithm>
#include <limits>

namespace onebase {

LRUKReplacer::LRUKReplacer(size_t num_frames, size_t k)
    : max_frames_(num_frames), k_(k) {}

auto LRUKReplacer::Evict(frame_id_t *frame_id) -> bool {
  std::lock_guard<std::mutex> lock(latch_);

  if (curr_size_ == 0) {
    return false;
  }

  frame_id_t victim = -1;
  bool found_inf = false;
  size_t earliest_inf_timestamp = std::numeric_limits<size_t>::max();
  size_t max_k_distance = 0;

  for (auto &[fid, entry] : entries_) {
    if (!entry.is_evictable_) {
      continue;
    }

    if (entry.history_.size() < k_) {
      if (!found_inf || entry.history_.front() < earliest_inf_timestamp) {
        found_inf = true;
        earliest_inf_timestamp = entry.history_.front();
        victim = fid;
      }
    } else if (!found_inf) {
      size_t k_distance = current_timestamp_ - entry.history_.front();
      if (k_distance >= max_k_distance) {
        max_k_distance = k_distance;
        victim = fid;
      }
    }
  }

  if (victim == -1) {
    return false;
  }

  *frame_id = victim;
  entries_.erase(victim);
  curr_size_--;
  return true;
}

void LRUKReplacer::RecordAccess(frame_id_t frame_id) {
  std::lock_guard<std::mutex> lock(latch_);

  if (frame_id < 0 || frame_id >= static_cast<frame_id_t>(max_frames_)) {
    return;
  }

  auto &entry = entries_[frame_id];
  entry.history_.push_back(current_timestamp_);

  if (entry.history_.size() > k_) {
    entry.history_.pop_front();
  }

  current_timestamp_++;
}

void LRUKReplacer::SetEvictable(frame_id_t frame_id, bool set_evictable) {
  std::lock_guard<std::mutex> lock(latch_);

  auto it = entries_.find(frame_id);
  if (it == entries_.end()) {
    return;
  }

  auto &entry = it->second;
  if (entry.is_evictable_ && !set_evictable) {
    curr_size_--;
  } else if (!entry.is_evictable_ && set_evictable) {
    curr_size_++;
  }
  entry.is_evictable_ = set_evictable;
}

void LRUKReplacer::Remove(frame_id_t frame_id) {
  std::lock_guard<std::mutex> lock(latch_);

  auto it = entries_.find(frame_id);
  if (it == entries_.end()) {
    return;
  }

  if (!it->second.is_evictable_) {
    throw OneBaseException("LRUKReplacer::Remove: frame is not evictable");
  }

  entries_.erase(it);
  curr_size_--;
}

auto LRUKReplacer::Size() const -> size_t {
  return curr_size_;
}

}  // namespace onebase
