#include "onebase/execution/executors/update_executor.h"
#include "onebase/catalog/catalog.h"
#include "onebase/common/exception.h"
#include "onebase/type/value.h"

namespace onebase {

UpdateExecutor::UpdateExecutor(ExecutorContext *exec_ctx, const UpdatePlanNode *plan,
                               std::unique_ptr<AbstractExecutor> child_executor)
    : AbstractExecutor(exec_ctx), plan_(plan), child_executor_(std::move(child_executor)) {}

void UpdateExecutor::Init() {
  has_updated_ = false;
  child_executor_->Init();
}

auto UpdateExecutor::Next(Tuple *tuple, RID *rid) -> bool {
  if (has_updated_) {
    return false;
  }
  has_updated_ = true;
  
  auto *catalog = GetExecutorContext()->GetCatalog();
  auto *table_info = catalog->GetTable(plan_->GetTableOid());
  auto *table = table_info->table_.get();
  
  int count = 0;
  Tuple old_tuple;
  RID old_rid;
  
  while (child_executor_->Next(&old_tuple, &old_rid)) {
    const auto &update_exprs = plan_->GetUpdateExpressions();
    std::vector<Value> new_values;
    for (const auto &expr : update_exprs) {
      new_values.push_back(expr->Evaluate(&old_tuple, &table_info->schema_));
    }
    Tuple new_tuple(std::move(new_values));
    table->UpdateTuple(old_rid, new_tuple);
    count++;
  }
  
  *tuple = Tuple(std::vector<Value>{Value(TypeId::INTEGER, count)});
  return true;
}

}  // namespace onebase