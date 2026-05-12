#include "onebase/concurrency/lock_manager.h"
#include "onebase/common/exception.h"

namespace onebase {

auto LockManager::LockShared(Transaction *txn, const RID &rid) -> bool {
  std::unique_lock<std::mutex> lock(latch_);

  // Check transaction state
  if (txn->GetState() == TransactionState::SHRINKING) {
    txn->SetState(TransactionState::ABORTED);
    return false;
  }
  if (txn->GetState() == TransactionState::ABORTED) {
    return false;
  }

  // Already held
  if (txn->IsSharedLocked(rid) || txn->IsExclusiveLocked(rid)) {
    return true;
  }

  // Get or create queue
  auto &queue = lock_table_[rid];

  // Add request
  queue.request_queue_.emplace_back(txn->GetTransactionId(), LockMode::SHARED);

  // Wait until no granted exclusive lock
  queue.cv_.wait(lock, [&]() {
    for (auto &req : queue.request_queue_) {
      if (req.granted_ && req.lock_mode_ == LockMode::EXCLUSIVE) {
        return false;
      }
    }
    return true;
  });

  // Check if aborted while waiting
  if (txn->GetState() == TransactionState::ABORTED) {
    for (auto it = queue.request_queue_.begin(); it != queue.request_queue_.end(); ++it) {
      if (it->txn_id_ == txn->GetTransactionId() && !it->granted_) {
        queue.request_queue_.erase(it);
        break;
      }
    }
    return false;
  }

  // Mark as granted
  for (auto &req : queue.request_queue_) {
    if (req.txn_id_ == txn->GetTransactionId() && !req.granted_) {
      req.granted_ = true;
      break;
    }
  }

  txn->GetSharedLockSet()->insert(rid);
  return true;
}

auto LockManager::LockExclusive(Transaction *txn, const RID &rid) -> bool {
  std::unique_lock<std::mutex> lock(latch_);

  // Check transaction state
  if (txn->GetState() == TransactionState::SHRINKING) {
    txn->SetState(TransactionState::ABORTED);
    return false;
  }
  if (txn->GetState() == TransactionState::ABORTED) {
    return false;
  }

  // Already held exclusively
  if (txn->IsExclusiveLocked(rid)) {
    return true;
  }

  auto &queue = lock_table_[rid];

  // Add request
  queue.request_queue_.emplace_back(txn->GetTransactionId(), LockMode::EXCLUSIVE);

  // Wait until no other granted locks
  queue.cv_.wait(lock, [&]() {
    for (auto &req : queue.request_queue_) {
      if (req.granted_ && req.txn_id_ != txn->GetTransactionId()) {
        return false;
      }
    }
    return true;
  });

  // Check if aborted while waiting
  if (txn->GetState() == TransactionState::ABORTED) {
    for (auto it = queue.request_queue_.begin(); it != queue.request_queue_.end(); ++it) {
      if (it->txn_id_ == txn->GetTransactionId() && !it->granted_) {
        queue.request_queue_.erase(it);
        break;
      }
    }
    return false;
  }

  // Mark as granted
  for (auto &req : queue.request_queue_) {
    if (req.txn_id_ == txn->GetTransactionId() && !req.granted_) {
      req.granted_ = true;
      break;
    }
  }

  txn->GetExclusiveLockSet()->insert(rid);
  return true;
}

auto LockManager::LockUpgrade(Transaction *txn, const RID &rid) -> bool {
  std::unique_lock<std::mutex> lock(latch_);

  // Check transaction state
  if (txn->GetState() == TransactionState::SHRINKING) {
    txn->SetState(TransactionState::ABORTED);
    return false;
  }
  if (txn->GetState() == TransactionState::ABORTED) {
    return false;
  }

  auto &queue = lock_table_[rid];

  // Only one upgrade at a time
  if (queue.upgrading_) {
    txn->SetState(TransactionState::ABORTED);
    return false;
  }

  queue.upgrading_ = true;

  // Find the SHARED request and change to EXCLUSIVE
  bool found = false;
  for (auto &req : queue.request_queue_) {
    if (req.txn_id_ == txn->GetTransactionId() && req.granted_ && req.lock_mode_ == LockMode::SHARED) {
      req.lock_mode_ = LockMode::EXCLUSIVE;
      found = true;
      break;
    }
  }

  if (!found) {
    queue.upgrading_ = false;
    return false;
  }

  // Wait until this transaction is the only holder
  queue.cv_.wait(lock, [&]() {
    for (auto &req : queue.request_queue_) {
      if (req.granted_ && req.txn_id_ != txn->GetTransactionId()) {
        return false;
      }
    }
    return true;
  });

  queue.upgrading_ = false;

  // Check if aborted while waiting
  if (txn->GetState() == TransactionState::ABORTED) {
    return false;
  }

  // Update lock sets
  txn->GetSharedLockSet()->erase(rid);
  txn->GetExclusiveLockSet()->insert(rid);
  return true;
}

auto LockManager::Unlock(Transaction *txn, const RID &rid) -> bool {
  std::unique_lock<std::mutex> lock(latch_);

  auto it_queue = lock_table_.find(rid);
  if (it_queue == lock_table_.end()) {
    return false;
  }

  auto &queue = it_queue->second;

  // Remove request from queue
  for (auto it = queue.request_queue_.begin(); it != queue.request_queue_.end(); ++it) {
    if (it->txn_id_ == txn->GetTransactionId()) {
      queue.request_queue_.erase(it);
      break;
    }
  }

  // Transition to SHRINKING (2PL rule)
  if (txn->GetState() == TransactionState::GROWING) {
    txn->SetState(TransactionState::SHRINKING);
  }

  // Update lock sets
  txn->GetSharedLockSet()->erase(rid);
  txn->GetExclusiveLockSet()->erase(rid);

  // Notify all waiting transactions
  queue.cv_.notify_all();

  return true;
}

}  // namespace onebase