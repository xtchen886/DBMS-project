#include "onebase/execution/executors/hash_join_executor.h"
#include "onebase/common/exception.h"

namespace onebase {

HashJoinExecutor::HashJoinExecutor(ExecutorContext *exec_ctx, const HashJoinPlanNode *plan,
                                    std::unique_ptr<AbstractExecutor> left_executor,
                                    std::unique_ptr<AbstractExecutor> right_executor)
    : AbstractExecutor(exec_ctx), plan_(plan),
      left_executor_(std::move(left_executor)), right_executor_(std::move(right_executor)) {}

void HashJoinExecutor::Init() {
  hash_table_.clear();
  result_tuples_.clear();
  cursor_ = 0;
  
  // Build phase: hash left table
  left_executor_->Init();
  const auto &left_schema = left_executor_->GetOutputSchema();
  const auto &right_schema = right_executor_->GetOutputSchema();
  const auto *left_key_expr = plan_->GetLeftKeyExpression().get();
  const auto *right_key_expr = plan_->GetRightKeyExpression().get();
  
  Tuple left_tuple;
  RID left_rid;
  
  while (left_executor_->Next(&left_tuple, &left_rid)) {
    auto key_val = left_key_expr->Evaluate(&left_tuple, &left_schema);
    std::string key = key_val.ToString();
    hash_table_[key].push_back(left_tuple);
  }
  
  // Probe phase: scan right table
  right_executor_->Init();
  Tuple right_tuple;
  RID right_rid;
  
  while (right_executor_->Next(&right_tuple, &right_rid)) {
    auto key_val = right_key_expr->Evaluate(&right_tuple, &right_schema);
    std::string key = key_val.ToString();
    
    auto it = hash_table_.find(key);
    if (it != hash_table_.end()) {
      for (const auto &l_tuple : it->second) {
        std::vector<Value> merged;
        for (const auto &v : l_tuple.GetValues()) {
          merged.push_back(v);
        }
        for (const auto &v : right_tuple.GetValues()) {
          merged.push_back(v);
        }
        result_tuples_.emplace_back(std::move(merged));
      }
    }
  }
}

auto HashJoinExecutor::Next(Tuple *tuple, RID *rid) -> bool {
  if (cursor_ >= result_tuples_.size()) {
    return false;
  }
  *tuple = result_tuples_[cursor_++];
  return true;
}

}  // namespace onebase