#include "onebase/execution/executors/sort_executor.h"
#include <algorithm>
#include "onebase/common/exception.h"

namespace onebase {

SortExecutor::SortExecutor(ExecutorContext *exec_ctx, const SortPlanNode *plan,
                            std::unique_ptr<AbstractExecutor> child_executor)
    : AbstractExecutor(exec_ctx), plan_(plan), child_executor_(std::move(child_executor)) {}

void SortExecutor::Init() {
  sorted_tuples_.clear();
  cursor_ = 0;
  
  child_executor_->Init();
  const auto &schema = child_executor_->GetOutputSchema();
  
  Tuple tuple;
  RID rid;
  while (child_executor_->Next(&tuple, &rid)) {
    sorted_tuples_.push_back(tuple);
  }
  
  const auto &order_bys = plan_->GetOrderBys();
  
  std::sort(sorted_tuples_.begin(), sorted_tuples_.end(),
    [&](const Tuple &a, const Tuple &b) {
      for (const auto &[is_asc, expr] : order_bys) {
        auto va = expr->Evaluate(&a, &schema);
        auto vb = expr->Evaluate(&b, &schema);
        auto lt = va.CompareLessThan(vb);
        auto gt = va.CompareGreaterThan(vb);
        if (!lt.IsNull() && lt.GetAsBoolean()) return is_asc;
        if (!gt.IsNull() && gt.GetAsBoolean()) return !is_asc;
      }
      return false;
    });
}

auto SortExecutor::Next(Tuple *tuple, RID *rid) -> bool {
  if (cursor_ >= sorted_tuples_.size()) {
    return false;
  }
  *tuple = sorted_tuples_[cursor_++];
  return true;
}

}  // namespace onebase