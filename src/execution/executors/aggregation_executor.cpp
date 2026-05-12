#include "onebase/execution/executors/aggregation_executor.h"
#include "onebase/common/exception.h"
#include "onebase/type/value.h"

namespace onebase {

AggregationExecutor::AggregationExecutor(ExecutorContext *exec_ctx, const AggregationPlanNode *plan,
                                          std::unique_ptr<AbstractExecutor> child_executor)
    : AbstractExecutor(exec_ctx), plan_(plan), child_executor_(std::move(child_executor)) {}

void AggregationExecutor::Init() {
  result_tuples_.clear();
  cursor_ = 0;
  
  child_executor_->Init();
  const auto &schema = child_executor_->GetOutputSchema();
  const auto &group_bys = plan_->GetGroupBys();
  const auto &aggregates = plan_->GetAggregates();
  const auto &agg_types = plan_->GetAggregateTypes();
  
  bool has_group_by = !group_bys.empty();
  size_t num_aggs = agg_types.size();
  
  struct AggState {
    size_t count_star = 0;
    std::vector<Value> sums;
    std::vector<size_t> sum_counts;
    std::vector<Value> mins;
    std::vector<Value> maxs;
  };
  
  // Initialize for all aggregates
  auto init_state = [&](AggState &s) {
    s.sums.resize(num_aggs);
    s.sum_counts.resize(num_aggs, 0);
    s.mins.resize(num_aggs);
    s.maxs.resize(num_aggs);
    for (size_t i = 0; i < num_aggs; i++) {
      s.sums[i] = Value(TypeId::INTEGER, 0);
    }
  };
  
  std::unordered_map<std::string, AggState> agg_map;
  Value null_int(TypeId::INTEGER);
  
  Tuple tuple;
  RID rid;
  bool has_any = false;
  
  while (child_executor_->Next(&tuple, &rid)) {
    has_any = true;
    
    std::string group_key;
    if (has_group_by) {
      for (size_t i = 0; i < group_bys.size(); i++) {
        auto val = group_bys[i]->Evaluate(&tuple, &schema);
        if (i > 0) group_key += ",";
        group_key += val.ToString();
      }
    }
    
    auto it = agg_map.find(group_key);
    if (it == agg_map.end()) {
      agg_map[group_key] = {};
      init_state(agg_map[group_key]);
      it = agg_map.find(group_key);
    }
    
    auto &state = it->second;
    state.count_star++;
    
    for (size_t i = 0; i < num_aggs; i++) {
      if (agg_types[i] == AggregationType::CountStarAggregate) {
        continue;
      }
      
      auto agg_val = aggregates[i]->Evaluate(&tuple, &schema);
      if (agg_val.IsNull()) continue;
      
      switch (agg_types[i]) {
        case AggregationType::CountAggregate:
          state.sum_counts[i]++;
          break;
        case AggregationType::SumAggregate:
          if (state.sum_counts[i] == 0) {
            state.sums[i] = agg_val;
          } else {
            state.sums[i] = state.sums[i].Add(agg_val);
          }
          state.sum_counts[i]++;
          break;
        case AggregationType::MinAggregate:
          if (state.sum_counts[i] == 0 || agg_val.CompareLessThan(state.mins[i]).GetAsBoolean()) {
            state.mins[i] = agg_val;
          }
          state.sum_counts[i]++;
          break;
        case AggregationType::MaxAggregate:
          if (state.sum_counts[i] == 0 || agg_val.CompareGreaterThan(state.maxs[i]).GetAsBoolean()) {
            state.maxs[i] = agg_val;
          }
          state.sum_counts[i]++;
          break;
        case AggregationType::CountStarAggregate:
          break;
      }
    }
  }
  
  if (!has_any && !has_group_by) {
    std::vector<Value> result_vals;
    for (size_t i = 0; i < num_aggs; i++) {
      switch (agg_types[i]) {
        case AggregationType::CountStarAggregate:
        case AggregationType::CountAggregate:
          result_vals.push_back(Value(TypeId::INTEGER, 0));
          break;
        default:
          result_vals.push_back(null_int);
          break;
      }
    }
    result_tuples_.emplace_back(std::move(result_vals));
    return;
  }
  
  for (auto &[key, state] : agg_map) {
    std::vector<Value> result_vals;
    
    if (has_group_by) {
      result_vals.push_back(Value(TypeId::VARCHAR, key));
    }
    
    for (size_t i = 0; i < num_aggs; i++) {
      switch (agg_types[i]) {
        case AggregationType::CountStarAggregate:
          result_vals.push_back(Value(TypeId::INTEGER, static_cast<int32_t>(state.count_star)));
          break;
        case AggregationType::CountAggregate:
          result_vals.push_back(Value(TypeId::INTEGER, static_cast<int32_t>(state.sum_counts[i])));
          break;
        case AggregationType::SumAggregate:
          if (state.sum_counts[i] > 0) {
            result_vals.push_back(state.sums[i]);
          } else {
            result_vals.push_back(null_int);
          }
          break;
        case AggregationType::MinAggregate:
          if (state.sum_counts[i] > 0) {
            result_vals.push_back(state.mins[i]);
          } else {
            result_vals.push_back(null_int);
          }
          break;
        case AggregationType::MaxAggregate:
          if (state.sum_counts[i] > 0) {
            result_vals.push_back(state.maxs[i]);
          } else {
            result_vals.push_back(null_int);
          }
          break;
      }
    }
    
    result_tuples_.emplace_back(std::move(result_vals));
  }
}

auto AggregationExecutor::Next(Tuple *tuple, RID *rid) -> bool {
  if (cursor_ >= result_tuples_.size()) {
    return false;
  }
  *tuple = result_tuples_[cursor_++];
  return true;
}

}  // namespace onebase