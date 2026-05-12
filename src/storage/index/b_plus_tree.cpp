#include "onebase/storage/index/b_plus_tree.h"
#include "onebase/storage/index/b_plus_tree_iterator.h"
#include <functional>
#include "onebase/common/exception.h"

namespace onebase {

template <typename KeyType, typename ValueType, typename KeyComparator>
BPLUSTREE_TYPE::BPlusTree(std::string name, BufferPoolManager *bpm, const KeyComparator &comparator,
                           int leaf_max_size, int internal_max_size)
    : Index(std::move(name)), bpm_(bpm), comparator_(comparator),
      leaf_max_size_(leaf_max_size), internal_max_size_(internal_max_size) {
  if (leaf_max_size_ == 0) {
    leaf_max_size_ = static_cast<int>(
        (ONEBASE_PAGE_SIZE - sizeof(BPlusTreePage) - sizeof(page_id_t)) /
        (sizeof(KeyType) + sizeof(ValueType)));
  }
  if (internal_max_size_ == 0) {
    internal_max_size_ = static_cast<int>(
        (ONEBASE_PAGE_SIZE - sizeof(BPlusTreePage)) /
        (sizeof(KeyType) + sizeof(page_id_t)));
  }
}

template <typename KeyType, typename ValueType, typename KeyComparator>
auto BPLUSTREE_TYPE::IsEmpty() const -> bool {
  if (root_page_id_ == INVALID_PAGE_ID) {
    return true;
  }
  auto it = const_cast<BPlusTree *>(this)->Begin();
  return it.IsEnd();
}

template <typename KeyType, typename ValueType, typename KeyComparator>
auto BPLUSTREE_TYPE::GetValue(const KeyType &key, std::vector<ValueType> *result) -> bool {
  if (root_page_id_ == INVALID_PAGE_ID) {
    return false;
  }

  page_id_t page_id = root_page_id_;
  Page *page;

  while (true) {
    page = bpm_->FetchPage(page_id);
    auto *tree_page = reinterpret_cast<BPlusTreePage *>(page->GetData());

    if (tree_page->IsLeafPage()) {
      break;
    }

    auto *internal = reinterpret_cast<InternalPage *>(page->GetData());
    page_id_t child_id = internal->Lookup(key, comparator_);
    bpm_->UnpinPage(page->GetPageId(), false);
    page_id = child_id;
  }

  auto *leaf = reinterpret_cast<LeafPage *>(page->GetData());
  ValueType value;
  bool found = leaf->Lookup(key, &value, comparator_);
  bpm_->UnpinPage(page->GetPageId(), false);

  if (found) {
    result->push_back(value);
  }
  return found;
}

template <typename KeyType, typename ValueType, typename KeyComparator>
auto BPLUSTREE_TYPE::Insert(const KeyType &key, const ValueType &value) -> bool {
  if (root_page_id_ == INVALID_PAGE_ID) {
    page_id_t new_page_id;
    Page *page = bpm_->NewPage(&new_page_id);
    auto *leaf = reinterpret_cast<LeafPage *>(page->GetData());
    leaf->Init(leaf_max_size_);
    root_page_id_ = new_page_id;
    leaf->Insert(key, value, comparator_);
    bpm_->UnpinPage(new_page_id, true);
    return true;
  }

  page_id_t page_id = root_page_id_;
  Page *page;

  while (true) {
    page = bpm_->FetchPage(page_id);
    auto *tree_page = reinterpret_cast<BPlusTreePage *>(page->GetData());

    if (tree_page->IsLeafPage()) {
      break;
    }

    auto *internal = reinterpret_cast<InternalPage *>(page->GetData());
    page_id_t child_id = internal->Lookup(key, comparator_);
    bpm_->UnpinPage(page->GetPageId(), false);
    page_id = child_id;
  }

  auto *leaf = reinterpret_cast<LeafPage *>(page->GetData());
  int insert_idx = leaf->Insert(key, value, comparator_);

  if (insert_idx == -1) {
    bpm_->UnpinPage(page->GetPageId(), false);
    return false;
  }

  if (leaf->GetSize() <= leaf->GetMaxSize()) {
    bpm_->UnpinPage(page->GetPageId(), true);
    return true;
  }

  page_id_t new_leaf_id;
  Page *new_page = bpm_->NewPage(&new_leaf_id);
  auto *new_leaf = reinterpret_cast<LeafPage *>(new_page->GetData());
  new_leaf->Init(leaf_max_size_);
  new_leaf->SetParentPageId(leaf->GetParentPageId());

  new_leaf->SetNextPageId(leaf->GetNextPageId());
  leaf->MoveHalfTo(new_leaf);
  leaf->SetNextPageId(new_leaf_id);
  KeyType split_key = new_leaf->KeyAt(0);

  bpm_->UnpinPage(new_leaf_id, true);

  page_id_t leaf_id = page->GetPageId();
  bpm_->UnpinPage(leaf_id, true);

  InsertIntoParent(leaf_id, split_key, new_leaf_id);

  return true;
}

template <typename KeyType, typename ValueType, typename KeyComparator>
void BPLUSTREE_TYPE::InsertIntoParent(page_id_t old_page_id, const KeyType &key, page_id_t new_page_id) {
  if (old_page_id == root_page_id_) {
    page_id_t new_root_id;
    Page *new_root_page = bpm_->NewPage(&new_root_id);
    auto *new_root = reinterpret_cast<InternalPage *>(new_root_page->GetData());
    new_root->Init(internal_max_size_);
    new_root->PopulateNewRoot(old_page_id, key, new_page_id);
    root_page_id_ = new_root_id;

    auto *old_page = bpm_->FetchPage(old_page_id);
    auto *old_tree = reinterpret_cast<BPlusTreePage *>(old_page->GetData());
    old_tree->SetParentPageId(new_root_id);
    bpm_->UnpinPage(old_page_id, true);

    auto *new_page = bpm_->FetchPage(new_page_id);
    auto *new_tree = reinterpret_cast<BPlusTreePage *>(new_page->GetData());
    new_tree->SetParentPageId(new_root_id);
    bpm_->UnpinPage(new_page_id, true);

    bpm_->UnpinPage(new_root_id, true);
    return;
  }

  auto *old_page = bpm_->FetchPage(old_page_id);
  auto *old_tree = reinterpret_cast<BPlusTreePage *>(old_page->GetData());
  page_id_t parent_id = old_tree->GetParentPageId();
  bpm_->UnpinPage(old_page_id, false);

  auto *parent_page = bpm_->FetchPage(parent_id);
  auto *parent = reinterpret_cast<InternalPage *>(parent_page->GetData());

  parent->InsertNodeAfter(old_page_id, key, new_page_id);

  if (parent->GetSize() <= parent->GetMaxSize()) {
    bpm_->UnpinPage(parent_id, true);
    return;
  }

  page_id_t new_internal_id;
  Page *new_internal_page = bpm_->NewPage(&new_internal_id);
  auto *new_internal = reinterpret_cast<InternalPage *>(new_internal_page->GetData());
  new_internal->Init(internal_max_size_);
  new_internal->SetParentPageId(parent->GetParentPageId());

  int parent_size = parent->GetSize();
  int half = parent_size / 2;
  KeyType middle_key = parent->KeyAt(half);

  int move_count = parent_size - half;
  for (int i = 0; i < move_count; i++) {
    new_internal->SetKeyAt(i, parent->KeyAt(half + i));
    new_internal->SetValueAt(i, parent->ValueAt(half + i));
  }
  new_internal->SetSize(move_count);
  parent->SetSize(half);

  for (int i = 0; i < move_count; i++) {
    page_id_t child_id = new_internal->ValueAt(i);
    auto *child_page = bpm_->FetchPage(child_id);
    auto *child_tree = reinterpret_cast<BPlusTreePage *>(child_page->GetData());
    child_tree->SetParentPageId(new_internal_id);
    bpm_->UnpinPage(child_id, true);
  }

  bpm_->UnpinPage(new_internal_id, true);
  bpm_->UnpinPage(parent_id, true);

  InsertIntoParent(parent_id, middle_key, new_internal_id);
}

template <typename KeyType, typename ValueType, typename KeyComparator>
void BPLUSTREE_TYPE::Remove(const KeyType &key) {
  if (root_page_id_ == INVALID_PAGE_ID) {
    return;
  }

  page_id_t page_id = root_page_id_;
  Page *page;

  while (true) {
    page = bpm_->FetchPage(page_id);
    auto *tree_page = reinterpret_cast<BPlusTreePage *>(page->GetData());

    if (tree_page->IsLeafPage()) {
      break;
    }

    auto *internal = reinterpret_cast<InternalPage *>(page->GetData());
    page_id_t child_id = internal->Lookup(key, comparator_);
    bpm_->UnpinPage(page->GetPageId(), false);
    page_id = child_id;
  }

  auto *leaf = reinterpret_cast<LeafPage *>(page->GetData());
  int remove_idx = leaf->RemoveAndDeleteRecord(key, comparator_);

  if (remove_idx == -1) {
    bpm_->UnpinPage(page->GetPageId(), false);
    return;
  }

  if (leaf->GetSize() == 0 && page_id == root_page_id_) {
    root_page_id_ = INVALID_PAGE_ID;
    bpm_->UnpinPage(page_id, true);
    return;
  }

  bpm_->UnpinPage(page_id, true);

  // If tree has no data left, clear the root
  auto it = Begin();
  if (it.IsEnd()) {
    root_page_id_ = INVALID_PAGE_ID;
  }
}

template <typename KeyType, typename ValueType, typename KeyComparator>
auto BPLUSTREE_TYPE::Begin() -> Iterator {
  if (root_page_id_ == INVALID_PAGE_ID) {
    return End();
  }

  page_id_t page_id = root_page_id_;
  Page *page;

  while (true) {
    page = bpm_->FetchPage(page_id);
    auto *tree_page = reinterpret_cast<BPlusTreePage *>(page->GetData());

    if (tree_page->IsLeafPage()) {
      break;
    }

    auto *internal = reinterpret_cast<InternalPage *>(page->GetData());
    page_id_t child_id = internal->ValueAt(0);
    bpm_->UnpinPage(page->GetPageId(), false);
    page_id = child_id;
  }

  auto *leaf = reinterpret_cast<LeafPage *>(page->GetData());

  while (leaf->GetSize() == 0) {
    page_id_t next_id = leaf->GetNextPageId();
    bpm_->UnpinPage(page->GetPageId(), false);
    if (next_id == INVALID_PAGE_ID) {
      return End();
    }
    page_id = next_id;
    page = bpm_->FetchPage(page_id);
    leaf = reinterpret_cast<LeafPage *>(page->GetData());
  }

  bpm_->UnpinPage(page->GetPageId(), false);
  return Iterator(page_id, 0, bpm_);
}

template <typename KeyType, typename ValueType, typename KeyComparator>
auto BPLUSTREE_TYPE::Begin(const KeyType &key) -> Iterator {
  if (root_page_id_ == INVALID_PAGE_ID) {
    return End();
  }

  page_id_t page_id = root_page_id_;
  Page *page;

  while (true) {
    page = bpm_->FetchPage(page_id);
    auto *tree_page = reinterpret_cast<BPlusTreePage *>(page->GetData());

    if (tree_page->IsLeafPage()) {
      break;
    }

    auto *internal = reinterpret_cast<InternalPage *>(page->GetData());
    page_id_t child_id = internal->Lookup(key, comparator_);
    bpm_->UnpinPage(page->GetPageId(), false);
    page_id = child_id;
  }

  auto *leaf = reinterpret_cast<LeafPage *>(page->GetData());
  int idx = leaf->KeyIndex(key, comparator_);
  if (idx >= leaf->GetSize()) {
    bpm_->UnpinPage(page->GetPageId(), false);
    return End();
  }
  bpm_->UnpinPage(page->GetPageId(), false);

  return Iterator(page_id, idx, bpm_);
}

template <typename KeyType, typename ValueType, typename KeyComparator>
auto BPLUSTREE_TYPE::End() -> Iterator {
  return Iterator(INVALID_PAGE_ID, 0);
}

template class BPlusTree<int, RID, std::less<int>>;

}  // namespace onebase