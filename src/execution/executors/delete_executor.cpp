#include "onebase/execution/executors/delete_executor.h"
#include "onebase/catalog/catalog.h"
#include "onebase/common/exception.h"
#include "onebase/type/value.h"

namespace onebase {

DeleteExecutor::DeleteExecutor(ExecutorContext *exec_ctx, const DeletePlanNode *plan,
                               std::unique_ptr<AbstractExecutor> child_executor)
    : AbstractExecutor(exec_ctx), plan_(plan), child_executor_(std::move(child_executor)) {}

void DeleteExecutor::Init() {
  has_deleted_ = false;
  child_executor_->Init();
}

auto DeleteExecutor::Next(Tuple *tuple, RID *rid) -> bool {
  if (has_deleted_) {
    return false;
  }
  has_deleted_ = true;
  
  auto *catalog = GetExecutorContext()->GetCatalog();
  auto *table_info = catalog->GetTable(plan_->GetTableOid());
  auto *table = table_info->table_.get();
  
  int count = 0;
  Tuple child_tuple;
  RID child_rid;
  
  while (child_executor_->Next(&child_tuple, &child_rid)) {
    auto indexes = catalog->GetTableIndexes(table_info->name_);
    for (auto *index_info : indexes) {
      int32_t key = child_tuple.GetValue(&table_info->schema_, index_info->key_attrs_[0]).GetAsInteger();
      index_info->RemoveEntry(key, child_rid);
    }
    table->DeleteTuple(child_rid);
    count++;
  }
  
  *tuple = Tuple(std::vector<Value>{Value(TypeId::INTEGER, count)});
  return true;
}

}  // namespace onebase