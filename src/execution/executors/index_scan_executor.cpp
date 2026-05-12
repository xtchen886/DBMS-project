#include "onebase/execution/executors/index_scan_executor.h"
#include "onebase/catalog/catalog.h"
#include "onebase/common/exception.h"

namespace onebase {

IndexScanExecutor::IndexScanExecutor(ExecutorContext *exec_ctx, const IndexScanPlanNode *plan)
    : AbstractExecutor(exec_ctx), plan_(plan) {}

void IndexScanExecutor::Init() {
  auto *catalog = GetExecutorContext()->GetCatalog();
  table_info_ = catalog->GetTable(plan_->GetTableOid());
  index_info_ = catalog->GetIndex(plan_->GetIndexOid());
  
  matching_rids_.clear();
  cursor_ = 0;
  
  const auto &lookup_key_ref = plan_->GetLookupKey();
  auto key_val = lookup_key_ref->Evaluate(nullptr, nullptr);
  int32_t key = key_val.GetAsInteger();
  
  const auto *rids = index_info_->LookupInteger(key);
  if (rids != nullptr) {
    const auto *predicate = plan_->GetPredicate().get();
    for (const auto &r : *rids) {
      auto tuple = table_info_->table_->GetTuple(r);
      if (predicate != nullptr) {
        auto val = predicate->Evaluate(&tuple, &table_info_->schema_);
        if (val.IsNull() || !val.GetAsBoolean()) continue;
      }
      matching_rids_.push_back(r);
    }
  }
}

auto IndexScanExecutor::Next(Tuple *tuple, RID *rid) -> bool {
  if (cursor_ >= matching_rids_.size()) {
    return false;
  }
  *rid = matching_rids_[cursor_];
  *tuple = table_info_->table_->GetTuple(matching_rids_[cursor_]);
  cursor_++;
  return true;
}

}  // namespace onebase