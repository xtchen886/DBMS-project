#include "onebase/execution/executors/seq_scan_executor.h"
#include "onebase/common/exception.h"
#include "onebase/catalog/catalog.h"
#include "onebase/storage/table/table_heap.h"

namespace onebase {

SeqScanExecutor::SeqScanExecutor(ExecutorContext *exec_ctx, const SeqScanPlanNode *plan)
    : AbstractExecutor(exec_ctx), plan_(plan) {}

void SeqScanExecutor::Init() {
  auto *catalog = GetExecutorContext()->GetCatalog();
  table_info_ = catalog->GetTable(plan_->GetTableOid());
  iter_ = table_info_->table_->Begin();
  end_ = table_info_->table_->End();
}

auto SeqScanExecutor::Next(Tuple *tuple, RID *rid) -> bool {
  const auto *predicate = plan_->GetPredicate().get();
  const auto &schema = table_info_->schema_;
  
  while (iter_ != end_) {
    Tuple current = *iter_;
    *rid = iter_.GetRID();
    ++iter_;
    
    // Populate values_ so GetValue(i) works for the test framework
    std::vector<Value> values;
    for (uint32_t i = 0; i < schema.GetColumnCount(); i++) {
      values.push_back(current.GetValue(&schema, i));
    }
    *tuple = Tuple(std::move(values));
    
    if (predicate != nullptr) {
      auto val = predicate->Evaluate(tuple, &schema);
      if (val.IsNull() || !val.GetAsBoolean()) {
        continue;
      }
    }
    
    return true;
  }
  
  return false;
}

}  // namespace onebase