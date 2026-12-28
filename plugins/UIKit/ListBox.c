#include "Layout.h"
#include <UIKit/UIKit.h>
#include <source/core/core_local.h>
#include <source/core/property/property_internal.h>
#include <include/geometry.h>
#include <math.h>
#include <stdlib.h>

static bool_t
_TrajectoryListBox_CreatePath(char const* text, bool_t smooth,
                              struct GeoPath* path)
{
  if (!text || !*text) return FALSE;
  struct vec3* points = NULL;
  size_t count = 0, capacity = 0;
  char const* cursor = text;
  while (*cursor) {
    while (*cursor == ' ' || *cursor == '\t' || *cursor == '\r' ||
           *cursor == '\n' || *cursor == ',' || *cursor == ';') cursor++;
    if (!*cursor) break;
    char* end = NULL;
    float x = strtof(cursor, &end);
    if (end == cursor || !isfinite(x)) { free(points); return FALSE; }
    cursor = end;
    while (*cursor == ' ' || *cursor == '\t' || *cursor == ',') cursor++;
    float y = strtof(cursor, &end);
    if (end == cursor || !isfinite(y)) { free(points); return FALSE; }
    cursor = end;
    if (count == capacity) {
      if (capacity > SIZE_MAX / 2 / sizeof(*points)) { free(points); return FALSE; }
      capacity = capacity ? capacity * 2 : 8;
      struct vec3 *next = realloc(points, capacity * sizeof(*points));
      if (!next) { free(points); return FALSE; }
      points = next;
    }
    points[count++] = (struct vec3){ x, y, 0 };
  }
  bool_t valid = count > 1 && GeoPath_Init(
    path, points, count, smooth ? kGeoPathCatmullRom : kGeoPathLinear,
    FALSE, 32);
  free(points);
  return valid;
}

struct ItemsControlEntry {
  struct Object *data, *view;
  struct ItemsControlEntry *next;
  int index;
  bool_t seen;
};

static int
ListBox_ItemIndex(struct Object *object, struct Object *data)
{
  if (!data) return -1;
  int index = 0;
  FOR_EACH_OBJECT(child, object) {
    struct Node *node = GetNode(child);
    if (!node || !node->DataContext) continue;
    if (CMP_GetObject(node->DataContext) == data) return index;
    index++;
  }
  return -1;
}

static struct Object *
ListBox_RowAtIndex(struct Object *object, int index)
{
  if (index < 0) return NULL;
  int current = 0;
  FOR_EACH_OBJECT(child, object) {
    struct Node *node = GetNode(child);
    if (!node || !node->DataContext) continue;
    if (current++ == index) return child;
  }
  return NULL;
}

static void
ItemsControl_ReleaseEntry(struct Object *owner, struct ItemsControlEntry *entry)
{
  struct ItemsControl *ic = GetItemsControl(owner);
  struct Object *host = ic && ic->_itemsHost ? ic->_itemsHost : owner;
  if (OBJ_GetParent(entry->view) == host) {
    if (GetListBox(owner))
      _SendMessage(owner, ListBox, ItemHidden, .ItemIndex = entry->index,
                   .Item = entry->data, .Row = entry->view);
    else if (GetTrajectoryListBox(owner))
      _SendMessage(owner, TrajectoryListBox, ItemHidden, .ItemIndex = entry->index,
                   .Item = entry->data, .Row = entry->view);
    OBJ_RemoveFromParent(entry->view);
  }
  OBJ_ReleaseRef(entry->view);
  OBJ_ReleaseRef(entry->data);
  free(entry);
}

static struct ItemsControlEntry **
ItemsControl_FindSlot(struct ItemsControlEntry **table, size_t capacity, struct Object *data)
{
  size_t slot = ((uintptr_t)data >> 4) & (capacity - 1);
  while (table[slot] && table[slot]->data != data) slot = (slot + 1) & (capacity - 1);
  return table + slot;
}

static void
ItemsControl_Synchronize(struct ItemsControl *ic)
{
  if (!ic) return;
  struct Object *hObject = CMP_GetObject(ic);
  struct Object *host = ic->_itemsHost ? ic->_itemsHost : hObject;
  ic->_started = TRUE;
  if (ic->_refreshing) { ic->_refreshPending = TRUE; return; }
  ic->_refreshing = TRUE;
  do {
    ic->_refreshPending = FALSE;
    struct Object *source = ic->ItemsSource ? CMP_GetObject(ic->ItemsSource) : NULL;
    if (source != ic->_observedSource) {
      if (source) OBJ_AddRef(source);
      if (ic->_observedSource) {
        core_UnobserveCollection(ic->_observedSource, hObject);
        OBJ_ReleaseRef(ic->_observedSource);
      }
      ic->_observedSource = source;
      if (source) core_ObserveCollection(source, hObject);
    }
    if (ic->_appliedTemplate != ic->ItemTemplate) {
      while (ic->_entries) {
        struct ItemsControlEntry *entry = ic->_entries;
        ic->_entries = entry->next;
        ItemsControl_ReleaseEntry(hObject, entry);
      }
      ic->_appliedTemplate = ic->ItemTemplate;
    }

    size_t count = 0, oldCount = 0, capacity = 8;
    if (source) FOR_EACH_OBJECT(data, source) { if (GetDataObject(data)) count++; }
    for (struct ItemsControlEntry *entry = ic->_entries; entry; entry = entry->next) oldCount++;
    while (capacity < (count + oldCount) * 2) capacity *= 2;
    struct ItemsControlEntry **table = calloc(capacity, sizeof(*table));
    struct ItemsControlEntry **ordered = count ? calloc(count, sizeof(*ordered)) : NULL;
    struct Object **snapshot = count ? calloc(count, sizeof(*snapshot)) : NULL;
    if (!table || (count && (!ordered || !snapshot))) {
      free(table); free(ordered); free(snapshot);
      break;
    }
    size_t index = 0;
    bool_t selectionPresent = !ic->SelectedItem || ic->_selectionManaged;
    /* A template's Start handler may mutate the source while rows are created. */
    if (source) FOR_EACH_OBJECT(data, source) {
      if (!GetDataObject(data)) continue;
      if (ic->SelectedItem && data == CMP_GetObject(ic->SelectedItem)) selectionPresent = TRUE;
      snapshot[index++] = data;
      OBJ_AddRef(data);
    }
    for (struct ItemsControlEntry *entry = ic->_entries; entry; entry = entry->next) {
      entry->seen = FALSE;
      *ItemsControl_FindSlot(table, capacity, entry->data) = entry;
    }
    for (index = 0; index < count; index++) {
      struct Object *data = snapshot[index];
      struct ItemsControlEntry **slot = ItemsControl_FindSlot(table, capacity, data);
      struct ItemsControlEntry *entry = *slot;
      if (!entry) {
        struct Object *view = (struct Object *)_SendMessage(hObject, ItemsControl, CreateContainer,
          .Item = data, .Template = ic->ItemTemplate);
        if (!view) view = ic->ItemTemplate
          ? OBJ_Instantiate(CMP_GetObject(ic->ItemTemplate)) : OBJ_Create(ID_TextBlock);
        if (!view) { OBJ_ReleaseRef(data); continue; }
        entry = calloc(1, sizeof(*entry));
        if (!entry) { OBJ_ReleaseRef(view); OBJ_ReleaseRef(data); continue; }
        entry->data = data;
        entry->view = view;
        entry->next = ic->_entries;
        ic->_entries = entry;
        *slot = entry;
        if (!ic->ItemTemplate && GetTextRun(view))
          PROP_SetStringValue(OBJ_FindLongProperty(view, ID_TextRun_Text), "Item");
        PROP_SetValue(OBJ_FindLongProperty(view, ID_Node_DataContext), &data);
      } else {
        OBJ_ReleaseRef(data);
      }
      entry->seen = TRUE;
      entry->index = (int)index;
      ordered[index] = entry;
      if (ic->ItemNamePrefix && *ic->ItemNamePrefix) {
        char name[MAX_PROPERTY_STRING];
        snprintf(name, sizeof(name), "%s%s", ic->ItemNamePrefix, OBJ_GetName(data));
        if (strcmp(OBJ_GetName(entry->view), name)) OBJ_SetName(entry->view, name);
      }
      if (OBJ_GetParent(entry->view) != host) {
        OBJ_AddChild(host, entry->view);
        if (GetListBox(hObject))
          _SendMessage(hObject, ListBox, ItemVisible, .ItemIndex = (int)index,
                       .Item = data, .Row = entry->view);
        else if (GetTrajectoryListBox(hObject))
          _SendMessage(hObject, TrajectoryListBox, ItemVisible, .ItemIndex = (int)index,
                       .Item = data, .Row = entry->view);
      }
    }
    struct ItemsControlEntry **link = &ic->_entries;
    while (*link) {
      struct ItemsControlEntry *entry = *link;
      if (entry->seen) { link = &entry->next; continue; }
      *link = entry->next;
      ItemsControl_ReleaseEntry(hObject, entry);
    }
    struct Object *before = NULL;
    for (index = count; index > 0; index--) {
      struct ItemsControlEntry *entry = ordered[index - 1];
      if (!entry) continue;
      if (OBJ_GetNext(entry->view) != before) OBJ_MoveBefore(entry->view, before);
      before = entry->view;
    }
    if (!selectionPresent) {
      struct Object *none = NULL;
      PROP_SetValue(OBJ_FindLongProperty(hObject, ID_ItemsControl_SelectedItem), &none);
    }
    free(snapshot); free(ordered); free(table);
    _SendMessage(hObject, ItemsControl, ItemsChanged);
  } while (ic->_refreshPending);
  ic->_refreshing = FALSE;
}

HANDLER(ItemsControl, Object, Start) {
  pItemsControl->_started = TRUE;
  ItemsControl_Synchronize(pItemsControl);
  return TRUE;
}

HANDLER(ItemsControl, Object, PropertyChanged) {
  if (!pPropertyChanged->Property) return FALSE;
  uint32_t identifier = PROP_GetLongIdentifier(pPropertyChanged->Property);
  if (identifier != ID_ItemsControl_ItemsSource && identifier != ID_ItemsControl_ItemTemplate) return FALSE;
  if (pItemsControl->_started || pItemsControl->_observedSource || pItemsControl->_entries)
    ItemsControl_Synchronize(pItemsControl);
  return FALSE;
}

HANDLER(ItemsControl, DataObject, CollectionChanged) {
  if (pCollectionChanged->Source != pItemsControl->_observedSource) return FALSE;
  ItemsControl_Synchronize(pItemsControl);
  return TRUE;
}

HANDLER(ItemsControl, ItemsControl, Refresh) {
  ItemsControl_Synchronize(pItemsControl);
  return TRUE;
}

HANDLER(ItemsControl, Object, Destroy) {
  if (pItemsControl->_observedSource) {
    core_UnobserveCollection(pItemsControl->_observedSource, hObject);
    OBJ_ReleaseRef(pItemsControl->_observedSource);
    pItemsControl->_observedSource = NULL;
  }
  while (pItemsControl->_entries) {
    struct ItemsControlEntry *entry = pItemsControl->_entries;
    pItemsControl->_entries = entry->next;
    ItemsControl_ReleaseEntry(hObject, entry);
  }
  return TRUE;
}

static const char *
ListBox_GetItemValue(struct Object *hObject, struct ListBox *pListBox, struct Object *item)
{
  struct Node *node = GetNode(item);
  if (!node || !node->DataContext) return NULL;

  struct Object *dataContext = CMP_GetObject(node->DataContext);
  if (!dataContext) return NULL;

  const char *valueProp = pListBox->ValueProperty;
  if (!valueProp || !valueProp[0]) valueProp = "Name";

  if (strcmp(valueProp, "Name") == 0) {
    return OBJ_GetName(dataContext);
  }

  struct Property *prop = OBJ_FindPropertyByPath(dataContext, valueProp);
  if (prop && PROP_GetType(prop) == kDataTypeString) {
    const char *value = *(const char * const *)PROP_GetValue(prop);
    if (value && value[0]) {
      return value;
    }
  }

  uint32_t childIdent = fnv1a32(valueProp);
  struct Object *child = OBJ_FindImmediateChild(dataContext, childIdent);
  if (child) {
    return OBJ_GetName(child);
  }
  return NULL;
}

static void
ListBox_SetItemSelected(struct Object *item, bool_t selected)
{
  if (!item) return;

  uint32_t flags = OBJ_GetFlags(item);
  uint32_t updated = selected ? (flags | OF_SELECTED) : (flags & ~OF_SELECTED);
  if (flags == updated) return;

  OBJ_SetFlags(item, updated);
  OBJ_SetDirty(item);
}

static void
ListBox_SyncLinkedPageHost(struct Object *hObject, const char *value)
{
  if (!value || !value[0]) return;

  struct Object *parent = OBJ_GetParent(hObject);
  if (!parent) return;

  FOR_EACH_OBJECT(sibling, parent) {
    if (!GetPageHost(sibling)) continue;

    struct Property *prop = OBJ_FindLongProperty(sibling, ID_PageHost_ActivePage);
    if (prop) {
      PROP_SetStringValue(prop, value);
    }
    return;
  }
}

static struct Object *
ListBox_PickItemFromPoint(struct Object *hObject, struct ListBox *pListBox, float x, float y)
{
  struct Node2D *node2D = GetNode2D(hObject);
  struct StackView *stack = GetStackView(hObject);
  if (!node2D || !stack) return NULL;

  int count = 0;
  FOR_EACH_OBJECT(child, hObject) {
    (void)child;
    count++;
  }
  if (count <= 0) return NULL;

  struct mat4 inv = MAT4_Inverse(&node2D->Matrix);
  struct vec3 local = MAT4_MultiplyVector3D(&inv, &(struct vec3){ x, y, 0 });

  float width = Node2D_GetFrame(node2D, kBox3FieldWidth);
  float height = Node2D_GetFrame(node2D, kBox3FieldHeight);

  int index = 0;
  if (stack->Direction == kDirectionHorizontal && width > 0) {
    float slot = width / (float)count;
    index = (int)(local.x / slot);
  } else if (height > 0) {
    float slot = height / (float)count;
    index = (int)(local.y / slot);
  }

  if (index < 0) index = 0;
  if (index >= count) index = count - 1;

  int i = 0;
  FOR_EACH_OBJECT(child, hObject) {
    if (i == index) {
      return child;
    }
    i++;
  }

  return NULL;
}

static void
ListBox_SetSelected(struct Object *hObject, struct ListBox *pListBox, struct Object *item, bool_t user)
{
  const char *newValue = ListBox_GetItemValue(hObject, pListBox, item);
  if (!newValue) return;

  const char *oldValue = pListBox->SelectedValue;
  struct ItemsControl *ic = GetItemsControl(hObject);
  struct Object *oldData = ic && ic->SelectedItem ? CMP_GetObject(ic->SelectedItem) : NULL;
  struct Node *itemNode = GetNode(item);
  struct Object *data = itemNode && itemNode->DataContext ? CMP_GetObject(itemNode->DataContext) : NULL;
  int previousIndex = ListBox_ItemIndex(hObject, oldData);
  int selectedIndex = ListBox_ItemIndex(hObject, data);
  bool_t changed = !oldValue || strcmp(oldValue, newValue) != 0;
  if (!changed) {
    if (user) {
      struct ListBox_ItemSelectedEventArgs args = { .ItemIndex = selectedIndex,
        .SelectedItemIndex = selectedIndex, .PreviousSelectedItemIndex = previousIndex,
        .Item = data, .Row = item };
      axPostMessageDataW(hObject, ID_ListBox_ItemSelected, 0, &args, sizeof(args));
    }
    return;
  }

  char *savedOld = oldValue ? strdup(oldValue) : NULL;

  struct Property *prop = OBJ_FindLongProperty(hObject, ID_ListBox_SelectedValue);
  if (prop) PROP_SetStringValue(prop, newValue);

  // Update SelectedItem from the clicked item's DataContext
  if (itemNode && itemNode->DataContext) {
    if (ic) {
      PROP_SetValue(OBJ_FindLongProperty(hObject, ID_ItemsControl_SelectedItem), &data);
    }
  }
  if (pListBox->SelectedItemIndex != selectedIndex)
    PROP_SetValue(OBJ_FindLongProperty(hObject, ID_ListBox_SelectedItemIndex), &selectedIndex);

  OBJ_SetDirty(hObject);

  struct ListBox_SelectionChangedEventArgs args = {
    .SelectedValue = pListBox->SelectedValue,
    .OldValue      = savedOld,
    .SelectedItemIndex = selectedIndex, .PreviousSelectedItemIndex = previousIndex,
  };
  axPostMessageDataW(hObject, ID_ListBox_SelectionChanged, 0, &args, sizeof(args));
  free(savedOld);
  if (user) {
    struct ListBox_ItemSelectedEventArgs selected = { .ItemIndex = selectedIndex,
      .SelectedItemIndex = selectedIndex, .PreviousSelectedItemIndex = previousIndex,
      .Item = data, .Row = item };
    axPostMessageDataW(hObject, ID_ListBox_ItemSelected, 0, &selected, sizeof(selected));
  }
}

static void
ListBox_UpdateTarget(struct Object *object, struct ListBox *list)
{
  if (!list->_targetID) return;
  int index = 0;
  struct Object *item = NULL;
  struct Node2D *row = NULL;
  FOR_EACH_LAYOUTABLE(child, object) {
    struct Node *node = GetNode(child);
    if (!node->DataContext) continue;
    struct Object *data = CMP_GetObject(node->DataContext);
    if (OBJ_GetUniqueID(data) == list->_targetID) {
      item = data;
      row = GetNode2D(child);
      break;
    }
    index++;
  }
  if (!item) {
    index = -1;
    list->_targetID = 0;
  }
  if (list->_targetPending || index != list->TargetIndex) {
    list->_targetPending = FALSE;
    PROP_SetValue(OBJ_FindLongProperty(object, ID_ListBox_TargetIndex), &index);
    struct ListBox_TargetChangedEventArgs args = { .Index = index, .ItemIndex = index, .Item = item };
    axPostMessageDataW(object, ID_ListBox_TargetChanged, 0, &args, sizeof(args));
  }
  if (!row) return;
  struct Node2D *view = GetNode2D(object);
  int axis = GetStackView(object)->Direction == kDirectionHorizontal ? 0 : 1;
  float viewport = Node2D_GetFrame(view, kBox3FieldWidth + axis);
  float size = Node2D_GetFrame(row, kBox3FieldWidth + axis);
  float center = Node2D_GetFrame(row, kBox3FieldX + axis) + size * 0.5f;
  float extent = view->_node->Size.Axis[axis].Scroll * view->Zoom;
  float destination = CLAMP(viewport * 0.5f - center * view->Zoom, MIN(0, viewport - extent), 0);
  struct vec2 offset = view->ContentOffset;
  if (axis) offset.y = destination;
  else offset.x = destination;
  PROP_SetValue(OBJ_FindLongProperty(object, ID_Node2D_ContentOffset), &offset);
}

static void
ListBox_TargetRow(struct Object *object, struct ListBox *list, struct Object *row)
{
  struct Node *node = GetNode(row);
  if (!node || !node->DataContext) return;
  uint32_t id = OBJ_GetUniqueID(CMP_GetObject(node->DataContext));
  list->_targetPending = list->_targetPending || list->_targetID != id;
  list->_targetID = id;
  if (Node2D_GetFrame(GetNode2D(row), kBox3FieldWidth) > 0) ListBox_UpdateTarget(object, list);
  else OBJ_SetDirty(object);
}

HANDLER(StackView, Node2D, ArrangeOverride);

HANDLER(ListBox, Node2D, ArrangeOverride)
{
  LRESULT result = StackView_ArrangeOverride(hObject, GetStackView(hObject), wParam, pArrangeOverride);
  if (pListBox->_targetPending) ListBox_UpdateTarget(hObject, pListBox);
  return result;
}

HANDLER(ListBox, ListBox, ScrollToItem)
{
  if (!pScrollToItem || !pScrollToItem->Value) return FALSE;
  FOR_EACH_LAYOUTABLE(child, hObject) {
    char const *value = ListBox_GetItemValue(hObject, pListBox, child);
    if (value && !strcmp(value, pScrollToItem->Value)) {
      ListBox_TargetRow(hObject, pListBox, child);
      return TRUE;
    }
  }
  return FALSE;
}

static void
ListBox_SyncToSelectedValue(struct Object *hObject, struct ListBox *pListBox)
{
  if (!pListBox->SelectedValue || !pListBox->SelectedValue[0]) return;

  struct ItemsControl *ic = GetItemsControl(hObject);

  FOR_EACH_OBJECT(child, hObject) {
    const char *val = ListBox_GetItemValue(hObject, pListBox, child);
    if (val && strcmp(val, pListBox->SelectedValue) == 0) {
      ListBox_SetItemSelected(child, TRUE);
      if (pListBox->CenterSelectedItem) ListBox_TargetRow(hObject, pListBox, child);
      // Sync SelectedItem to this child's DataContext
      struct Node *itemNode = GetNode(child);
      if (itemNode && itemNode->DataContext && ic) {
        struct Object *data = CMP_GetObject(itemNode->DataContext);
        PROP_SetValue(OBJ_FindLongProperty(hObject, ID_ItemsControl_SelectedItem), &data);
      }
    } else {
      ListBox_SetItemSelected(child, FALSE);
    }
  }
}

HANDLER(ListBox, ItemsControl, ItemsChanged) {
  if (pListBox->_targetID && !pListBox->_targetPending)
    ListBox_UpdateTarget(hObject, pListBox);
  if (!pListBox->SelectedValue || !*pListBox->SelectedValue) {
    // An authored index may be set before the item source creates any rows.
    struct Object *first = ListBox_RowAtIndex(hObject, MAX(0, pListBox->SelectedItemIndex));
    if (!first) first = ListBox_RowAtIndex(hObject, 0);
    if (!first) return TRUE;
    ListBox_SetSelected(hObject, pListBox, first, FALSE);
  } else {
    // restore selection matching existing SelectedValue
    ListBox_SyncToSelectedValue(hObject, pListBox);
  }
  struct ItemsControl *ic = GetItemsControl(hObject);
  struct Object *selected = ic && ic->SelectedItem ? CMP_GetObject(ic->SelectedItem) : NULL;
  int selectedIndex = ListBox_ItemIndex(hObject, selected);
  if (pListBox->SelectedItemIndex != selectedIndex)
    PROP_SetValue(OBJ_FindLongProperty(hObject, ID_ListBox_SelectedItemIndex), &selectedIndex);
  return TRUE;
}

// ListBox_PropertyChanged — sync SelectedValue from binding
HANDLER(ListBox, Object, PropertyChanged) {
  if (!pPropertyChanged->Property)
    return FALSE;

  uint32_t id = PROP_GetLongIdentifier(pPropertyChanged->Property);
  if (id == ID_ListBox_CenterSelectedItem &&
      pListBox->CenterSelectedItem)
    ListBox_SyncToSelectedValue(hObject, pListBox);
  if (id == ID_ListBox_SelectedValue) {
    ListBox_SyncToSelectedValue(hObject, pListBox);
    ListBox_SyncLinkedPageHost(hObject, pListBox->SelectedValue);
  } else if (id == ID_ListBox_SelectedItemIndex) {
    struct Object *row = ListBox_RowAtIndex(hObject, pListBox->SelectedItemIndex);
    if (row) ListBox_SetSelected(hObject, pListBox, row, FALSE);
    else if (!ListBox_RowAtIndex(hObject, 0)) return FALSE;
  } else if (id != ID_ItemsControl_SelectedItem) return FALSE;
  struct ItemsControl *ic = GetItemsControl(hObject);
  struct Object *selected = ic && ic->SelectedItem ? CMP_GetObject(ic->SelectedItem) : NULL;
  int selectedIndex = ListBox_ItemIndex(hObject, selected);
  if (pListBox->SelectedItemIndex != selectedIndex)
    PROP_SetValue(OBJ_FindLongProperty(hObject, ID_ListBox_SelectedItemIndex), &selectedIndex);

  return FALSE;
}

// ListBox_LeftButtonUp — find clicked child and select it
HANDLER(ListBox, Node, LeftButtonUp) {
  struct Object *clickedChild = NULL;

  FOR_EACH_OBJECT(child, hObject) {
    struct Object *hit = (struct Object *)_SendMessage(child, Node, HitTest,
      .x = pLeftButtonUp->x,
      .y = pLeftButtonUp->y);
    if (hit) {
      clickedChild = child;
      break;
    }
  }

  if (!clickedChild) {
    clickedChild = ListBox_PickItemFromPoint(hObject, pListBox,
      pLeftButtonUp->x,
      pLeftButtonUp->y);
  }

  if (clickedChild) {
    ListBox_SetSelected(hObject, pListBox, clickedChild, TRUE);
    return TRUE;
  }

  return FALSE;
}

// ListBox_SelectItem — select an item by its value
HANDLER(ListBox, ListBox, SelectItem) {
  if (!pSelectItem->Value || !pSelectItem->Value[0]) return FALSE;

  FOR_EACH_OBJECT(child, hObject) {
    const char *val = ListBox_GetItemValue(hObject, pListBox, child);
    if (val && strcmp(val, pSelectItem->Value) == 0) {
      ListBox_SetSelected(hObject, pListBox, child, FALSE);
      return TRUE;
    }
  }

  return FALSE;
}

// The cursor is the midpoint of a vertical arc. Tangent extensions keep the
// order monotone on long lists instead of wrapping distant rows back onscreen.
static int
TrajectoryListBox_UpdateRows(struct Object *object, struct TrajectoryListBox *trajectory)
{
  struct Node2D *view = GetNode2D(object);
  float radius = MAX(1, trajectory->TrajectoryRadius);
  float spacing = MAX(1, trajectory->ItemSpacing);
  float centerX = Node2D_GetFrame(view, kBox3FieldWidth) * 0.5f;
  float centerY = Node2D_GetFrame(view, kBox3FieldHeight) * CLAMP(trajectory->CursorOffset, 0, 1);
  struct GeoPath authoredPath = {0};
  bool_t hasAuthoredPath = _TrajectoryListBox_CreatePath(trajectory->Path,
                                                         trajectory->SmoothPath,
                                                         &authoredPath);
  int index = 0, target = -1;
  struct Object *item = NULL;
  float best = INFINITY;
  FOR_EACH_OBJECT(child, object) {
    struct Node2D *row = GetNode2D(child);
    struct Node *node = GetNode(child);
    if (!row || !node->DataContext) continue;
    float s = index * spacing + view->ContentOffset.y;
    float x, y;
    if (hasAuthoredPath) {
      struct vec3 point = GeoPath_Sample(&authoredPath,
        authoredPath.length * 0.5f + s, FALSE, TRUE);
      x = point.x;
      y = point.y;
    } else {
      float angle = CLAMP(s / radius, -M_PI / 3, M_PI / 3);
      float tangent = s - radius * angle;
      x = centerX + radius * (1 - cosf(angle)) + tangent * sinf(angle);
      y = centerY + radius * sinf(angle) + tangent * cosf(angle);
    }
    // The parent matrix already translates all children by ContentOffset.
    Node2D_SetFrame(row, kBox3FieldX, x - Node2D_GetFrame(row, kBox3FieldWidth) * 0.5f);
    Node2D_SetFrame(row, kBox3FieldY, y - view->ContentOffset.y - Node2D_GetFrame(row, kBox3FieldHeight) * 0.5f);
    if (fabsf(s) < best) {
      best = fabsf(s);
      target = index;
      item = CMP_GetObject(node->DataContext);
    }
    index++;
  }
  GeoPath_Destroy(&authoredPath);
  uint32_t id = item ? OBJ_GetUniqueID(item) : 0;
  if (target != trajectory->TargetIndex || id != trajectory->_targetID) {
    trajectory->_targetID = id;
    PROP_SetValue(OBJ_FindLongProperty(object, ID_TrajectoryListBox_TargetIndex), &target);
    struct TrajectoryListBox_TargetChangedEventArgs args = { .Index = target, .ItemIndex = target, .Item = item };
    axPostMessageDataW(object, ID_TrajectoryListBox_TargetChanged, 0, &args, sizeof(args));
  }
  return index;
}

HANDLER(TrajectoryListBox, Node2D, ArrangeOverride)
{
  FOR_EACH_OBJECT(child, hObject) {
    if (!GetNode2D(child) || !GetNode(child)->DataContext) continue;
    struct Size measured = Layout_Measure(child, pArrangeOverride->Width, pArrangeOverride->Height);
    Layout_Arrange(child, .Width = measured.width, .Height = measured.height);
  }
  int count = TrajectoryListBox_UpdateRows(hObject, pTrajectoryListBox);
  float extent = pArrangeOverride->Height + MAX(0, count - 1) * MAX(1, pTrajectoryListBox->ItemSpacing);
  PROP_SetValue(OBJ_FindLongProperty(hObject, ID_Node_ScrollHeight), &extent);
  return Layout_Return(pArrangeOverride, pArrangeOverride->Width, pArrangeOverride->Height);
}

HANDLER(TrajectoryListBox, ItemsControl, ItemsChanged)
{
  struct ItemsControl *items = GetItemsControl(hObject);
  if (items->SelectedItem) {
    int index = ListBox_ItemIndex(hObject, CMP_GetObject(items->SelectedItem));
    if (index != pTrajectoryListBox->SelectedItemIndex)
      PROP_SetValue(OBJ_FindLongProperty(hObject, ID_TrajectoryListBox_SelectedItemIndex), &index);
  } else {
    struct Object *row = ListBox_RowAtIndex(hObject, pTrajectoryListBox->SelectedItemIndex);
    if (row) {
      struct Object *data = CMP_GetObject(GetNode(row)->DataContext);
      PROP_SetValue(OBJ_FindLongProperty(hObject, ID_ItemsControl_SelectedItem), &data);
    }
  }
  return TRUE;
}

HANDLER(TrajectoryListBox, Object, PropertyChanged)
{
  if (!pPropertyChanged->Property) return FALSE;
  uint32_t id = PROP_GetLongIdentifier(pPropertyChanged->Property);
  if (id == ID_Node2D_ContentOffset) TrajectoryListBox_UpdateRows(hObject, pTrajectoryListBox);
  else if (id == ID_ItemsControl_SelectedItem) {
    struct ItemsControl *items = GetItemsControl(hObject);
    struct Object *selected = items && items->SelectedItem ? CMP_GetObject(items->SelectedItem) : NULL;
    int selectedIndex = ListBox_ItemIndex(hObject, selected);
    if (pTrajectoryListBox->SelectedItemIndex != selectedIndex)
      PROP_SetValue(OBJ_FindLongProperty(hObject, ID_TrajectoryListBox_SelectedItemIndex), &selectedIndex);
  } else if (id == ID_TrajectoryListBox_SelectedItemIndex) {
    struct Object *row = ListBox_RowAtIndex(hObject, pTrajectoryListBox->SelectedItemIndex);
    if (row && GetNode(row)->DataContext) {
      struct Object *item = CMP_GetObject(GetNode(row)->DataContext);
      PROP_SetValue(OBJ_FindLongProperty(hObject, ID_ItemsControl_SelectedItem), &item);
    }
  }
  return FALSE;
}

HANDLER(TrajectoryListBox, Node, LeftButtonUp)
{
  FOR_EACH_OBJECT(child, hObject) {
    struct Node *node = GetNode(child);
    if (!node || !node->DataContext) continue;
    struct Object *hit = (struct Object *)_SendMessage(child, Node, HitTest,
      .x = pLeftButtonUp->x, .y = pLeftButtonUp->y);
    if (!hit) continue;
    struct Object *item = CMP_GetObject(node->DataContext);
    struct ItemsControl *items = GetItemsControl(hObject);
    struct Object *previous = items && items->SelectedItem ? CMP_GetObject(items->SelectedItem) : NULL;
    int selectedIndex = ListBox_ItemIndex(hObject, item);
    int previousIndex = ListBox_ItemIndex(hObject, previous);
    struct Property *selected = OBJ_FindLongProperty(hObject, ID_ItemsControl_SelectedItem);
    if (selected) PROP_SetValue(selected, &item);
    if (pTrajectoryListBox->SelectedItemIndex != selectedIndex)
      PROP_SetValue(OBJ_FindLongProperty(hObject, ID_TrajectoryListBox_SelectedItemIndex), &selectedIndex);
    axPostMessageDataW(hObject, ID_TrajectoryListBox_ItemSelected, 0,
      &(struct TrajectoryListBox_ItemSelectedEventArgs){ .ItemIndex = selectedIndex,
        .SelectedItemIndex = selectedIndex, .PreviousSelectedItemIndex = previousIndex,
        .Item = item, .Row = child },
      sizeof(struct TrajectoryListBox_ItemSelectedEventArgs));
    return TRUE;
  }
  return FALSE;
}
