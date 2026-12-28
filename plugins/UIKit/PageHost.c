#include <UIKit/UIKit.h>
#include <filesystem/filesystem.h>

#define PAGE_HISTORY_MAX 32
#define NAVIGATION_STACK_MAX 32

static void
_SetActivePage(struct Object *hObject, struct PageHost *pPageHost, struct Page *pPage)
{
  struct Page *previous = pPageHost->_activePage;
  if (previous != pPage) {
    _SendMessage(hObject, PageHost, NavigationStarted);
    if (previous) {
      _SendMessage(CMP_GetObject(previous), Page, Deactivated);
    }
  }
  pPageHost->_activePage = pPage;

  FOR_EACH_OBJECT(hChild, hObject) {
    struct Page *childPage = GetPage(hChild);
    struct Node *childNode = GetNode(hChild);
    if (!childPage || !childNode) continue;

    childNode->Visible = (childPage == pPage);
  }
  if (previous != pPage) {
    if (pPage) _SendMessage(CMP_GetObject(pPage), Page, Activated);
    _SendMessage(hObject, PageHost, NavigationFinished);
  }
}

static struct Page *
PageHost_FindPageByPath(struct Object *hObject, const char* path)
{
  FOR_EACH_OBJECT(hChild, hObject) {
    struct Page *pPage = GetPage(hChild);
    if (pPage && pPage->Path && strcmp(pPage->Path, path) == 0) {
      return pPage;
    }
    struct Page *pFound = PageHost_FindPageByPath(hChild, path);
    if (pFound) return pFound;
  }
  return NULL;
}

static struct Page *
PageHost_FindPageByKey(struct Object *hObject, const char* key)
{
  FOR_EACH_OBJECT(hChild, hObject) {
    struct Page *pPage = GetPage(hChild);
    if (pPage && OBJ_GetName(hChild) && strcmp(OBJ_GetName(hChild), key) == 0) {
      return pPage;
    }
  }
  return NULL;
}

static void
PageHost_SyncActivePage(struct Object *hObject, struct PageHost *pPageHost,
                        lpcString_t key)
{
  if (!key || !key[0]) {
    return;
  }
  struct Page *pTarget = PageHost_FindPageByKey(hObject, key);
  if (pTarget) {
    _SetActivePage(hObject, pPageHost, pTarget);
  }
}

static bool_t
PageHost_Activate(struct Object *hostObject, struct PageHost *host,
                  struct Page *target)
{
  if (!target || host->_activePage == target) return target != NULL;
  if (host->_activePage && host->_historySize < PAGE_HISTORY_MAX)
    host->_historyStack[host->_historySize++] = host->_activePage;
  _SetActivePage(hostObject, host, target);
  return TRUE;
}

static bool_t
PageHost_Move(struct Object *hostObject, struct PageHost *host, int direction)
{
  int count = 0, current = -1;
  FOR_EACH_OBJECT(child, hostObject) {
    struct Page *page = GetPage(child);
    if (!page) continue;
    if (page == host->_activePage) current = count;
    count++;
  }
  if (!count) return FALSE;
  if (current < 0) current = direction > 0 ? -1 : count;
  int target = current + direction;
  if (target < 0 || target >= count) {
    if (!host->LoopSubPages) return FALSE;
    target = target < 0 ? count - 1 : 0;
  }
  int index = 0;
  FOR_EACH_OBJECT(child, hostObject) {
    struct Page *page = GetPage(child);
    if (!page) continue;
    if (index++ == target) return PageHost_Activate(hostObject, host, page);
  }
  return FALSE;
}

static bool_t
Page_NavigateTo(struct Object *pageObject, struct Page *page)
{
  for (struct Object *parent = OBJ_GetParent(pageObject); parent;
       parent = OBJ_GetParent(parent)) {
    struct PageHost *host = GetPageHost(parent);
    if (host) return PageHost_Activate(parent, host, page);
  }
  return FALSE;
}

HANDLER(Page, Page, Navigate) {
  return Page_NavigateTo(hObject, pPage);
}

HANDLER(Page, Page, NavigateParent) {
  struct Object *target = OBJ_GetParent(hObject);
  while (target && !GetPage(target)) target = OBJ_GetParent(target);
  if (!target) return FALSE;
  struct Object *owner = OBJ_GetParent(target);
  while (owner && !GetPageHost(owner)) owner = OBJ_GetParent(owner);
  if (!owner) return FALSE;
  return PageHost_Activate(owner, GetPageHost(owner), GetPage(target));
}

// PageHost_NavigateToPage
HANDLER(PageHost, PageHost, NavigateToPage) {
  struct Page *pTarget = PageHost_FindPageByPath(hObject, pNavigateToPage->URL);
  if (!pTarget) {
    Con_Error("Page not found: %s", pNavigateToPage->URL);
    return FALSE;
  }
  if (!CMP_GetObject(pTarget)) {
    Con_Error("Page object not found for path: %s", pNavigateToPage->URL);
    return FALSE;
  }
  if (pNavigateToPage->DataContext) {
    PROP_InvalidateBindingPaths();
    struct Object *dataContext = CMP_GetObject(pNavigateToPage->DataContext);
    PROP_SetValue(OBJ_FindLongProperty(CMP_GetObject(pTarget), ID_Node_DataContext),
                  &dataContext);
  }
  if (pPageHost->_activePage == pTarget) return TRUE;
  return PageHost_Activate(hObject, pPageHost, pTarget);
}

// PageHost_NavigateBack
HANDLER(PageHost, PageHost, NavigateBack) {
  if (pPageHost->_historySize <= 0) return FALSE;

  struct Page *pPrev = pPageHost->_historyStack[--pPageHost->_historySize];
  _SetActivePage(hObject, pPageHost, pPrev);

  return TRUE;
}

HANDLER(PageHost, PageHost, NavigateNext) {
  return PageHost_Move(hObject, pPageHost, 1);
}

HANDLER(PageHost, PageHost, NavigatePrevious) {
  return PageHost_Move(hObject, pPageHost, -1);
}

static void
NavigationHost_UpdateCanGoBack(struct Object *hObject, struct NavigationHost *pNavigationHost)
{
  bool_t canGoBack = pNavigationHost->_stackSize > 1;
  struct Property *prop = OBJ_FindLongProperty(hObject, ID_NavigationHost_CanGoBack);
  if (prop) PROP_SetValue(prop, &canGoBack);
}

static void
NavigationHost_InitRoot(struct Object *hObject, struct NavigationHost *pNavigationHost)
{
  if (pNavigationHost->_stackSize) return;
  FOR_EACH_OBJECT(child, hObject) {
    struct Page *page = GetPage(child);
    if (!page) continue;
    pNavigationHost->_stack[pNavigationHost->_stackSize++] = page;
    break;
  }
  NavigationHost_UpdateCanGoBack(hObject, pNavigationHost);
}

HANDLER(NavigationHost, Node, ViewDidLoad) {
  NavigationHost_InitRoot(hObject, pNavigationHost);
  return FALSE;
}

HANDLER(NavigationHost, NavigationHost, Push) {
  if (!pPush->Path || !*pPush->Path) return Con_Error("NavigationHost.Push missing Path"), FALSE;
  NavigationHost_InitRoot(hObject, pNavigationHost);
  if (pNavigationHost->_stackSize >= NAVIGATION_STACK_MAX)
    return Con_Error("NavigationHost stack is full"), FALSE;

  struct Object *target = FS_LoadObject(pPush->Path);
  if (!target) return Con_Error("NavigationHost.Push failed to load: %s", pPush->Path), FALSE;
  struct Page *page = GetPage(target);
  if (!page) {
    OBJ_ReleaseRef(target);
    return Con_Error("NavigationHost.Push template is not a Page: %s", pPush->Path), FALSE;
  }
  if (pPush->DataContext) {
    struct Object *data = CMP_GetObject(pPush->DataContext);
    PROP_SetValue(OBJ_FindLongProperty(target, ID_Node_DataContext), &data);
  }
  OBJ_AddChild(hObject, target);
  OBJ_ReleaseRef(target);
  pNavigationHost->_stack[pNavigationHost->_stackSize++] = page;
  _SetActivePage(hObject, GetPageHost(hObject), page);
  NavigationHost_UpdateCanGoBack(hObject, pNavigationHost);
  return TRUE;
}

HANDLER(NavigationHost, NavigationHost, Pop) {
  NavigationHost_InitRoot(hObject, pNavigationHost);
  if (pNavigationHost->_stackSize <= 1) return FALSE;

  struct Page *current = pNavigationHost->_stack[--pNavigationHost->_stackSize];
  struct Page *previous = pNavigationHost->_stack[pNavigationHost->_stackSize - 1];
  pNavigationHost->_stack[pNavigationHost->_stackSize] = NULL;
  _SetActivePage(hObject, GetPageHost(hObject), previous);
  OBJ_RemoveFromParent(CMP_GetObject(current));
  NavigationHost_UpdateCanGoBack(hObject, pNavigationHost);
  return TRUE;
}

// PageHost_Start — sync initial ActivePage if set before ViewDidLoad
HANDLER(PageHost, Object, Start) {
  lpcString_t key = pPageHost->DefaultSubPage && *pPageHost->DefaultSubPage
                      ? pPageHost->DefaultSubPage : pPageHost->ActivePage;
  PageHost_SyncActivePage(hObject, pPageHost, key);
  return FALSE;
}

// PageHost_PropertyChanged — watch ActivePage for binding-driven navigation
HANDLER(PageHost, Object, PropertyChanged) {
  if (!pPropertyChanged->Property)
    return FALSE;

  if (PROP_GetLongIdentifier(pPropertyChanged->Property) == ID_PageHost_ActivePage) {
    PageHost_SyncActivePage(hObject, pPageHost, pPageHost->ActivePage);
  } else if (PROP_GetLongIdentifier(pPropertyChanged->Property) == ID_PageHost_DefaultSubPage) {
    PageHost_SyncActivePage(hObject, pPageHost, pPageHost->DefaultSubPage);
  }

  return FALSE;
}

// PageHost_ViewDidLoad
HANDLER(PageHost, Node, ViewDidLoad) {
  struct Page *initial = pPageHost->_activePage;
  if (!initial) {
    lpcString_t key = pPageHost->DefaultSubPage && *pPageHost->DefaultSubPage
                        ? pPageHost->DefaultSubPage : pPageHost->ActivePage;
    if (key && *key) initial = PageHost_FindPageByKey(hObject, key);
  }
  FOR_EACH_OBJECT(hChild, hObject) {
    if (!initial) initial = GetPage(hChild);
    if (initial) break;
  }
  if (initial) _SetActivePage(hObject, pPageHost, initial);
  return TRUE;
}

// Page_Create
HANDLER(Page, Object, Create) {
  pPage->_node = GetNode(hObject);
  return FALSE;
}

// Page_Start — load page content from Source if set
HANDLER(Page, Object, Start) {
  if (pPage->Source && pPage->Source[0]) {
    struct Object *content = FS_LoadObject(pPage->Source);
    if (content) {
      OBJ_AddChild(hObject, content);
    }
  }
  return FALSE;
}
