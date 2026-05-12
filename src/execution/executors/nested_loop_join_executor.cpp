#include "onebase/execution/executors/nested_loop_join_executor.h"
#include "onebase/common/exception.h"

namespace onebase {

NestedLoopJoinExecutor::NestedLoopJoinExecutor(ExecutorContext *exec_ctx,
                                                const NestedLoopJoinPlanNode *plan,
                                                std::unique_ptr<AbstractExecutor> left_executor,
                                                std::unique_ptr<AbstractExecutor> right_executor)
    : AbstractExecutor(exec_ctx), plan_(plan),
      left_executor_(std::move(left_executor)), right_executor_(std::move(right_executor)) {}

void NestedLoopJoinExecutor::Init() {
  result_tuples_.clear();
  cursor_ = 0;
  
  left_executor_->Init();
  
  const auto *predicate = plan_->GetPredicate().get();
  const auto &left_schema = left_executor_->GetOutputSchema();
  const auto &right_schema = right_executor_->GetOutputSchema();
  
  Tuple left_tuple;
  RID left_rid;
  
  while (left_executor_->Next(&left_tuple, &left_rid)) {
    right_executor_->Init();
    Tuple right_tuple;
    RID right_rid;
    
    while (right_executor_->Next(&right_tuple, &right_rid)) {
      if (predicate != nullptr) {
        auto val = predicate->EvaluateJoin(&left_tuple, &left_schema, &right_tuple, &right_schema);
        if (val.IsNull() || !val.GetAsBoolean()) {
          continue;
        }
      }
      
      std::vector<Value> merged;
      for (const auto &v : left_tuple.GetValues()) {
        merged.push_back(v);
      }
      for (const auto &v : right_tuple.GetValues()) {
        merged.push_back(v);
      }
      result_tuples_.emplace_back(std::move(merged));
    }
  }
}

auto NestedLoopJoinExecutor::Next(Tuple *tuple, RID *rid) -> bool {
  if (cursor_ >= result_tuples_.size()) {
    return false;
  }
  *tuple = result_tuples_[cursor_++];
  return true;
}

}  // namespace onebase