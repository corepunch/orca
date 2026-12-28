/* XML scene loading and format-neutral API aliases. */
#include <source/filesystem/fs_local.h>
#include <source/core/core_local.h>
#include <ctype.h>
#include <limits.h>

#include <source/filesystem/readers/xml.inc>

ORCA_API const char *FS_GetSceneExtension(void) { return ORCA_SCENE_EXTENSION; }
ORCA_API const char *FS_GetSceneTemplate(void) { return ORCA_SCENE_TEMPLATE; }
ORCA_API struct Object *FS_LoadObjectFromDisk(const char *path) { return FS_LoadObject(path); }
ORCA_API struct Object *FS_LoadObjectFromString(const char *source) { return FS_LoadObjectFromXmlString(source); }
ORCA_API const char *FS_SerializeObjectToString(const struct Object *object) { return FS_SerializeObjectToXmlString(object); }

/* Legacy XML data names delegate to the data parser. */
struct Object *
FS_LoadObjectFromXmlWithSchema(lpcString_t path, const struct ds_schema *schema)
{
  return FS_LoadXmlDataTree(path, schema);
}

ORCA_API struct Object *
FS_LoadObjectFromXmlStringWithSchema(lpcString_t source, lpcString_t schema)
{
  return FS_LoadXmlDataStringWithSchema(source, schema);
}

/* Only the engine resolves projects, runs bindings and creates scene objects.
 * One worker drains all queued file reads and XML parses. */
struct SceneLoad {
  struct SceneLoad *next;
  char *source;
  path_t fileName;
  FILE *stream;
  struct file *bytes;
  xmlDocPtr document;
  bool_t library, ready, cancelled;
};

static struct {
  axmutex_t mutex;
  axthread_t thread;
  struct SceneLoad *head, *tail;
  bool_t running;
} sceneWorker;

static void
FS_FreeSceneLoad(struct SceneLoad *load)
{
  if (load->stream) fclose(load->stream);
  if (load->bytes) FS_FreeFile(load->bytes);
  if (load->document) xmlFreeDoc(load->document);
  free(load->source);
  free(load);
}

static void
FS_ReadScene(struct SceneLoad *load)
{
  if (load->stream) {
    FILE *stream = load->stream;
    if (fseek(stream, 0, SEEK_END)) return;
    long size = ftell(stream);
    if (size <= 0 || size > INT_MAX || fseek(stream, 0, SEEK_SET)) return;
    load->bytes = malloc(sizeof(struct file) + size + 1);
    if (!load->bytes) return;
    if (fread(load->bytes->data, 1, size, stream) != (size_t)size) {
      free(load->bytes);
      load->bytes = NULL;
      return;
    }
    load->bytes->size = (uint32_t)size;
    load->bytes->data[size] = 0;
    fclose(load->stream);
    load->stream = NULL;
  }
  if (load->bytes) {
    load->document = xml_scene_parse((char const *)load->bytes->data, load->bytes->size, load->fileName);
    if (load->document) {
      FS_FreeFile(load->bytes);
      load->bytes = NULL;
    }
  }
}

static void
FS_SceneWorker(void *unused)
{
  (void)unused;
  for (;;) {
    axMutexLock(sceneWorker.mutex);
    struct SceneLoad *load = sceneWorker.head;
    if (!load) {
      sceneWorker.running = FALSE;
      axMutexUnlock(sceneWorker.mutex);
      return;
    }
    sceneWorker.head = load->next;
    if (!sceneWorker.head) sceneWorker.tail = NULL;
    bool_t cancelled = load->cancelled;
    axMutexUnlock(sceneWorker.mutex);

    if (!cancelled) FS_ReadScene(load);
    axMutexLock(sceneWorker.mutex);
    load->ready = TRUE;
    cancelled = load->cancelled;
    axMutexUnlock(sceneWorker.mutex);
    if (cancelled) FS_FreeSceneLoad(load);
  }
}

void
FS_StopSceneWorker(void)
{
  if (!sceneWorker.mutex) return;
  axThreadJoin(sceneWorker.thread);
  axMutexDestroy(sceneWorker.mutex);
  memset(&sceneWorker, 0, sizeof(sceneWorker));
}

static bool_t
FS_ResolveScene(struct SceneLoad *load, char const *path)
{
  char const *slash = strrchr(path, '/');
  char const *dot = strrchr(slash ? slash + 1 : path, '.');
  if (dot && strcmp(dot, ".xml")) return FALSE;
  int n = snprintf(load->fileName, sizeof(load->fileName), "%s%s", path, dot ? "" : ".xml");
  if (n <= 0 || n >= (int)sizeof(load->fileName)) return FALSE;
  if (!dot && slash && slash[1] && !FS_FileExists(load->fileName)) {
    snprintf(load->fileName, sizeof(load->fileName), "%.*s.xml", (int)(slash - path), path);
    load->library = TRUE;
  }
  load->stream = FS_OpenSceneStream(load->fileName);
  // Archive readers own engine state. Take their byte snapshot before parsing.
  if (!load->stream) load->bytes = FS_LoadFile(load->fileName);
  // Missing files still complete through the same asynchronous failure path.
  return TRUE;
}

struct SceneLoad *
FS_BeginSceneLoad(lpcString_t path)
{
  if (!path || !*path) return NULL;
  struct SceneLoad *load = calloc(1, sizeof(*load));
  if (!load) return NULL;
  load->source = strdup(path);
  if (!load->source || !FS_ResolveScene(load, path)) {
    FS_FreeSceneLoad(load);
    return NULL;
  }
  if (!sceneWorker.mutex) sceneWorker.mutex = axMutexCreate();
  if (!sceneWorker.mutex) {
    FS_FreeSceneLoad(load);
    return NULL;
  }
  axMutexLock(sceneWorker.mutex);
  if (!sceneWorker.running) {
    // The previous worker released the lock on its way out.
    axThreadJoin(sceneWorker.thread);
    sceneWorker.thread = axThreadCreate(FS_SceneWorker, NULL);
    if (!sceneWorker.thread) {
      axMutexUnlock(sceneWorker.mutex);
      FS_FreeSceneLoad(load);
      return NULL;
    }
    sceneWorker.running = TRUE;
  }
  if (sceneWorker.tail) sceneWorker.tail->next = load;
  else sceneWorker.head = load;
  sceneWorker.tail = load;
  axMutexUnlock(sceneWorker.mutex);
  return load;
}

void
FS_CancelSceneLoad(struct SceneLoad *load)
{
  if (!load) return;
  if (!sceneWorker.mutex) {
    FS_FreeSceneLoad(load);
    return;
  }
  axMutexLock(sceneWorker.mutex);
  bool_t ready = load->ready;
  load->cancelled = TRUE;
  axMutexUnlock(sceneWorker.mutex);
  // A queued or in-flight request is disposed by the worker.
  if (ready) FS_FreeSceneLoad(load);
}

bool_t
FS_PollSceneLoad(struct SceneLoad *load, struct Object **result)
{
  if (!load || !result || !sceneWorker.mutex) return FALSE;
  axMutexLock(sceneWorker.mutex);
  bool_t ready = load->ready;
  axMutexUnlock(sceneWorker.mutex);
  if (!ready) return FALSE;
  if (!load->document && load->bytes) {
    // Legacy positional syntax needs runtime class metadata.
    char *source = strndup((char const *)load->bytes->data, load->bytes->size);
    if (source && strlen(source) == load->bytes->size)
      load->document = xml_scene_document(source, load->bytes->size, load->fileName);
    free(source);
  }
  xmlNodePtr root = load->document ? xmlDocGetRootElement(load->document) : NULL;
  if (root && load->library)
    root = xml_scene_entry(load->document, strrchr(load->source, '/') + 1);
  *result = root ? FS_BuildObjectTree(root, load->source) : NULL;
  FS_FreeSceneLoad(load);
  return TRUE;
}
