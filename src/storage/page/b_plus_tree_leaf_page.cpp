#include "onebase/storage/page/b_plus_tree_leaf_page.h"
#include <functional>
#include "onebase/common/exception.h"

namespace onebase {

template <typename KeyType, typename ValueType, typename KeyComparator>
void B_PLUS_TREE_LEAF_PAGE_TYPE::Init(int max_size) {
  SetPageType(IndexPageType::LEAF_PAGE);
  SetMaxSize(max_size);
  SetSize(0);
  next_page_id_ = INVALID_PAGE_ID;
}

template <typename KeyType, typename ValueType, typename KeyComparator>
auto B_PLUS_TREE_LEAF_PAGE_TYPE::KeyAt(int index) const -> KeyType {
  return array_[index].first;
}

template <typename KeyType, typename ValueType, typename KeyComparator>
auto B_PLUS_TREE_LEAF_PAGE_TYPE::ValueAt(int index) const -> ValueType {
  return array_[index].second;
}

template <typename KeyType, typename ValueType, typename KeyComparator>
auto B_PLUS_TREE_LEAF_PAGE_TYPE::KeyIndex(const KeyType &key, const KeyComparator &comparator) const -> int {
  int low = 0;
  int high = GetSize() - 1;
  
  while (low <= high) {
    int mid = low + (high - low) / 2;
    if (comparator(array_[mid].first, key)) {
      low = mid + 1;
    } else {
      high = mid - 1;
    }
  }
  return low;
}

template <typename KeyType, typename ValueType, typename KeyComparator>
auto B_PLUS_TREE_LEAF_PAGE_TYPE::Lookup(const KeyType &key, ValueType *value,
                                         const KeyComparator &comparator) const -> bool {
  int idx = KeyIndex(key, comparator);
  if (idx < GetSize() && !comparator(key, array_[idx].first) && !comparator(array_[idx].first, key)) {
    *value = array_[idx].second;
    return true;
  }
  return false;
}

template <typename KeyType, typename ValueType, typename KeyComparator>
auto B_PLUS_TREE_LEAF_PAGE_TYPE::Insert(const KeyType &key, const ValueType &value,
                                         const KeyComparator &comparator) -> int {
  int idx = KeyIndex(key, comparator);
  
  if (idx < GetSize() && !comparator(key, array_[idx].first) && !comparator(array_[idx].first, key)) {
    return -1;
  }
  
  int size = GetSize();
  for (int i = size; i > idx; i--) {
    array_[i] = array_[i - 1];
  }
  
  array_[idx] = {key, value};
  IncreaseSize(1);
  return idx;
}

template <typename KeyType, typename ValueType, typename KeyComparator>
auto B_PLUS_TREE_LEAF_PAGE_TYPE::RemoveAndDeleteRecord(const KeyType &key,
                                                        const KeyComparator &comparator) -> int {
  int idx = KeyIndex(key, comparator);
  if (idx >= GetSize() || comparator(key, array_[idx].first) || comparator(array_[idx].first, key)) {
    return -1;
  }
  
  int size = GetSize();
  for (int i = idx; i < size - 1; i++) {
    array_[i] = array_[i + 1];
  }
  IncreaseSize(-1);
  return idx;
}

template <typename KeyType, typename ValueType, typename KeyComparator>
void B_PLUS_TREE_LEAF_PAGE_TYPE::MoveHalfTo(BPlusTreeLeafPage *recipient) {
  int size = GetSize();
  int half = size / 2;
  int move_count = size - half;
  
  for (int i = 0; i < move_count; i++) {
    recipient->array_[i] = array_[half + i];
  }
  
  recipient->SetSize(move_count);
  SetSize(half);
}

template <typename KeyType, typename ValueType, typename KeyComparator>
void B_PLUS_TREE_LEAF_PAGE_TYPE::MoveAllTo(BPlusTreeLeafPage *recipient) {
  int size = GetSize();
  int recipient_size = recipient->GetSize();
  
  for (int i = 0; i < size; i++) {
    recipient->array_[recipient_size + i] = array_[i];
  }
  
  recipient->SetSize(recipient_size + size);
  SetSize(0);
}

template <typename KeyType, typename ValueType, typename KeyComparator>
void B_PLUS_TREE_LEAF_PAGE_TYPE::MoveFirstToEndOf(BPlusTreeLeafPage *recipient) {
  int recipient_size = recipient->GetSize();
  recipient->array_[recipient_size] = array_[0];
  recipient->IncreaseSize(1);
  
  int size = GetSize();
  for (int i = 0; i < size - 1; i++) {
    array_[i] = array_[i + 1];
  }
  IncreaseSize(-1);
}

template <typename KeyType, typename ValueType, typename KeyComparator>
void B_PLUS_TREE_LEAF_PAGE_TYPE::MoveLastToFrontOf(BPlusTreeLeafPage *recipient) {
  int recipient_size = recipient->GetSize();
  for (int i = recipient_size; i > 0; i--) {
    recipient->array_[i] = recipient->array_[i - 1];
  }
  
  int size = GetSize();
  recipient->array_[0] = array_[size - 1];
  recipient->IncreaseSize(1);
  IncreaseSize(-1);
}

template class BPlusTreeLeafPage<int, RID, std::less<int>>;

}  // namespace onebase