#import <Foundation/Foundation.h>
#import <UIKit/UIApplication.h>
#import <UIKit/UIScene.h>
#import <UIKit/UISceneOptions.h>
#import <UIKit/UISceneSession.h>
#import <UIKit/UISceneConfiguration.h>
#import <UserNotifications/UserNotifications.h>
#import <UIKit/UIWindowScene.h>
#import <UIKit/UIOpenURLContext.h>
#import <UIKit/UIAccessibility.h>
#import <QuartzCore/CADisplayLink.h>
#import <QuartzCore/QuartzCore.h>
#if ORCA_METAL
#include <source/renderer/metal/metal.h>
#else
#import <OpenGLES/ES3/gl.h>
#endif

#include <include/api.h>
#include <include/renderer.h>
#include <core/core.h>
#include <generated/UIKit/UIKit.h>
#include <libs/platform/ios/ios_local.h>
#include <float.h>
#include <unistd.h>
#include "ios_scroll.h"
#include "ios_accessibility.h"
#include "ios_input.h"
#include <source/core/animation.h>
#include "notifications/notifications_native.h"
#include "signin/signin_native.h"

int luaopen_orca(lua_State *L);

struct OrcaFrameProfile {
  BOOL enabled;
  unsigned callbacks, gaps, paints;
  double drawCalls, mtlCalls;
  double start, last, lastTimestamp;
  double resumeTotal, resumeMax, callbackTotal, callbackMax;
  double gapTotal, gapMax, timestampGapTotal, timestampGapMax;
  double durationTotal, intervalTotal, targetLeadTotal, targetLeadMin;
};

// Message ids are hashes; name the ones that drive animation and input.
static char const *message_name(uint32_t message, char *buffer, size_t size)
{
  static char const *const names[] = {
    "Object.Animate", "Window.Paint", "ResumeCoroutine", "StopCoroutine", "ScrollWheel", "WindowPaint", "Window.Resized", "Timer.Tick", "Object.Timer",
    "Object.PropertyChanged", "Node.ScrollWheel", "Node.LeftButtonDragged",
    "Node.LeftButtonDown", "Node.LeftButtonUp", "Node.MouseMoved", "Node.KeyDown",
  };
  for (size_t i = 0; i < sizeof(names) / sizeof(*names); i++)
    if (fnv1a32(names[i]) == message) return names[i];
  snprintf(buffer, size, "0x%08x", message);
  return buffer;
}

static void profile_messages(void)
{
  struct MessageStat stats[12];
  int n = SV_TakeMessageStats(stats, sizeof(stats) / sizeof(*stats));
  if (!n) return;
  fprintf(stderr, "[ios messages]");
  for (int i = 0; i < n; i++) {
    char buffer[16];
    fprintf(stderr, " %s(%s)=%u/%.1fms/max%.1f", message_name(stats[i].message, buffer, sizeof(buffer)),
            stats[i].className ? stats[i].className : "-", stats[i].count, stats[i].totalMs, stats[i].maxMs);
  }
  fputc('\n', stderr);
}

static void profile_frame(struct OrcaFrameProfile *p, CADisplayLink *link,
                           double started, double resumeDuration, double finished)
{
  if (!p->start) {
    p->start = started;
    p->targetLeadMin = link.targetTimestamp - started;
  }
  // A callback that painted leaves the renderer's counters for that paint.
  static unsigned lastPainted;
  unsigned painted = ios_paint_count();
  if (painted != lastPainted) {
    uint32_t drawCalls, mtlCalls;
    R_GetFrameStats(&drawCalls, &mtlCalls);
    lastPainted = painted;
    p->drawCalls += drawCalls;
    p->mtlCalls += mtlCalls;
  }
  if (p->last) {
    double gap = started - p->last, timestampGap = link.timestamp - p->lastTimestamp;
    p->gapTotal += gap;
    p->gapMax = MAX(p->gapMax, gap);
    p->timestampGapTotal += timestampGap;
    p->timestampGapMax = MAX(p->timestampGapMax, timestampGap);
    p->gaps++;
  }
  p->last = started;
  p->lastTimestamp = link.timestamp;
  p->callbacks++;
  p->resumeTotal += resumeDuration;
  p->resumeMax = MAX(p->resumeMax, resumeDuration);
  p->callbackTotal += finished - started;
  p->callbackMax = MAX(p->callbackMax, finished - started);
  p->durationTotal += link.duration;
  p->intervalTotal += link.targetTimestamp - link.timestamp;
  p->targetLeadTotal += link.targetTimestamp - started;
  p->targetLeadMin = MIN(p->targetLeadMin, link.targetTimestamp - started);
  double elapsed = finished - p->start;
  if (elapsed < 1) return;
  double count = p->callbacks, gaps = MAX(p->gaps, 1u);
  unsigned paints = ios_paint_count();
  double paintCount = MAX(paints - p->paints, 1u);
  fprintf(stderr, "[ios frames] callbacks=%u paints=%u elapsed=%.3fs rate=%.2f/s paint_rate=%.2f/s "
    "draws_per_paint=%.0f gl_calls_per_paint=%.0f "
    "resume_ms=%.2f/max%.2f callback_ms=%.2f/max%.2f "
    "wall_gap_ms=%.2f/max%.2f display_gap_ms=%.2f/max%.2f "
    "duration_ms=%.2f target_interval_ms=%.2f target_lead_ms=%.2f/min%.2f preferred_fps=%ld\n",
    p->callbacks, paints - p->paints, elapsed, count / elapsed, (paints - p->paints) / elapsed,
    p->drawCalls / paintCount, p->mtlCalls / paintCount,
    p->resumeTotal * 1000 / count, p->resumeMax * 1000,
    p->callbackTotal * 1000 / count, p->callbackMax * 1000,
    p->gapTotal * 1000 / gaps, p->gapMax * 1000,
    p->timestampGapTotal * 1000 / gaps, p->timestampGapMax * 1000,
    p->durationTotal * 1000 / count, p->intervalTotal * 1000 / count,
    p->targetLeadTotal * 1000 / count, p->targetLeadMin * 1000,
    (long)link.preferredFramesPerSecond);
  double phases[kTracePhaseCount];
  TRACE_TakeTiming(phases);
  // Frame minus the paint phases is Lua: message handlers and afterPaint.
  double painting = phases[kTracePhasePrograms] + phases[kTracePhaseBeginFrame] + phases[kTracePhaseLayout] +
    phases[kTracePhaseRender] + phases[kTracePhaseScrollSync] + phases[kTracePhasePresent];
  fprintf(stderr, "[ios phases] per_paint_ms programs=%.2f layout=%.2f render=%.2f present=%.2f "
    "begin_frame=%.2f scroll_sync=%.2f per_callback_ms frame=%.2f other=%.2f\n",
    phases[kTracePhasePrograms] / paintCount, phases[kTracePhaseLayout] / paintCount,
    phases[kTracePhaseRender] / paintCount, phases[kTracePhasePresent] / paintCount,
    phases[kTracePhaseBeginFrame] / paintCount, phases[kTracePhaseScrollSync] / paintCount,
    phases[kTracePhaseFrame] / count, (phases[kTracePhaseFrame] - painting) / count);
  profile_messages();
  *p = (struct OrcaFrameProfile){ .enabled = YES, .start = finished, .paints = paints,
    .last = started, .lastTimestamp = link.timestamp, .targetLeadMin = DBL_MAX };
}

@interface OrcaSceneDelegate : UIResponder <UIWindowSceneDelegate> {
  lua_State *_lua, *_coroutine;
  CADisplayLink *_displayLink;
  CGSize _nativeViewport;
  CFRunLoopObserverRef _wakeObserver;
  BOOL _stepping, _booted, _active;
  struct OrcaFrameProfile _frameProfile;
}
- (void)wake;
@end

// Rendering is event-driven: the display link only paces queued messages and
// pauses while the queue is empty. Messages wake the main run loop, and this
// observer resumes the link when one is waiting.
static void wake_display(CFRunLoopObserverRef observer, CFRunLoopActivity activity, void *delegate)
{
  (void)observer; (void)activity;
  [(OrcaSceneDelegate *)delegate wake];
}

static uint32_t animation_time(void *context)
{
  (void)context;
  return (uint32_t)(uint64_t)(CACurrentMediaTime() * 1000);
}

@implementation OrcaSceneDelegate
- (void)wake
{
  // Never widen the batch of a running frame; nested run loops can call this.
  if (_stepping || !_active || !_displayLink.paused) return;
  ios_begin_message_frame();
  if (ios_messages_ready()) {
    ANIM_SetPaused(FALSE);
    _displayLink.paused = NO;
  }
}

- (void)stop
{
  ORCA_IOS_ClearScrollViews();
  ORCA_IOS_Input_Clear();
  if (_wakeObserver) {
    CFRunLoopRemoveObserver(CFRunLoopGetMain(), _wakeObserver, kCFRunLoopCommonModes);
    CFRelease(_wakeObserver);
    _wakeObserver = NULL;
  }
  [_displayLink invalidate];
  [_displayLink release];
  _displayLink = nil;
  if (_lua) lua_close(_lua);
  _lua = _coroutine = NULL;
}

- (BOOL)start
{
  char const *profile = getenv("ORCA_PROFILE_FRAMES");
  _frameProfile.enabled = profile && *profile && strcmp(profile, "0");
  SV_EnableMessageStats(_frameProfile.enabled);
  TRACE_EnableTiming(_frameProfile.enabled);
  NSString *resources = [NSBundle mainBundle].resourcePath;
  NSString *project = [[NSBundle mainBundle] objectForInfoDictionaryKey:@"ORCAProject"] ?: @"project";
  project = [resources stringByAppendingPathComponent:project];
  if (chdir(project.fileSystemRepresentation)) {
    NSLog(@"ORCA: cannot open project at %@", project);
    return NO;
  }
  ANIM_SetPaused(FALSE);
  _booted = NO;
  _lua = luaL_newstate();
  if (!_lua) return NO;
  *(void **)lua_getextraspace(_lua) = NULL;
  luaL_openlibs(_lua);
  lua_pushstring(_lua, [NSBundle mainBundle].executablePath.fileSystemRepresentation);
  lua_setglobal(_lua, "EXENAME");
  lua_pushstring(_lua, [resources stringByAppendingPathComponent:@"share"].fileSystemRepresentation);
  lua_setglobal(_lua, "SHAREDIR");
  lua_pushstring(_lua, resources.fileSystemRepresentation);
  lua_setglobal(_lua, "LIBDIR");
  lua_pushstring(_lua, resources.fileSystemRepresentation);
  lua_setglobal(_lua, "PLUGDIR");
  lua_pushstring(_lua, project.fileSystemRepresentation);
  lua_setglobal(_lua, "PROJECTDIR");
  lua_pushstring(_lua, project.fileSystemRepresentation);
  lua_setglobal(_lua, "DATADIR");
  luaL_requiref(_lua, "orca", luaopen_orca, 0);
  lua_pop(_lua, 1);
  ios_set_paint_message(ID_Window_Paint);
  char const *bootstrap =
    "package.path = SHAREDIR..'/?.lua;'..SHAREDIR..'/?/init.lua;'..package.path\n"
    "local Application = require 'orca.core.application'\n"
    "local Startup = require 'orca.core.startup'\n"
    "local app = assert(Startup.open(Application, DATADIR))\n"
    "return app:run()\n";
  _coroutine = lua_newthread(_lua);
  if (luaL_loadstring(_coroutine, bootstrap) != LUA_OK) {
    NSLog(@"ORCA: %s", lua_tostring(_coroutine, -1));
    [self stop];
    return NO;
  }
  return YES;
}

- (void)frame:(CADisplayLink *)sender
{
  if (_stepping || !_coroutine) return;
  _stepping = YES;
  CGSize viewport = ios_view.bounds.size;
  if (!CGSizeEqualToSize(viewport, _nativeViewport)) {
    ORCA_IOS_ClearScrollViews();
    _nativeViewport = viewport;
  }
  ios_begin_message_frame();
  // Nothing changed: draw nothing and sleep until the next message.
  if (_booted && !ios_messages_ready()) {
    ANIM_SetPaused(TRUE);
    _displayLink.paused = YES;
    _stepping = NO;
    return;
  }
  _booted = YES;
  ANIM_BeginFrame();
  double started = _frameProfile.enabled ? CACurrentMediaTime() : 0;
  int nresults = 0;
  double resumeStarted = _frameProfile.enabled ? CACurrentMediaTime() : 0;
  TRACE_Begin(kTracePhaseFrame);
  int status = lua_resume(_coroutine, _lua, 0, &nresults);
  TRACE_End(kTracePhaseFrame);
  double resumed = _frameProfile.enabled ? CACurrentMediaTime() : 0;
  if (status == LUA_YIELD) {
    lua_pop(_coroutine, nresults);
    struct Object *focus = core_GetFocus();
    struct Input *input = focus ? GetInput(focus) : NULL;
    UIKeyboardType keyboard = UIKeyboardTypeDefault;
    if (input) switch (input->Type) {
      case kInputTypeNumber: keyboard = UIKeyboardTypeNumberPad; break;
      case kInputTypePhone: keyboard = UIKeyboardTypePhonePad; break;
      case kInputTypeEmail: keyboard = UIKeyboardTypeEmailAddress; break;
      case kInputTypeUrl: keyboard = UIKeyboardTypeURL; break;
      case kInputTypeDecimal: keyboard = UIKeyboardTypeDecimalPad; break;
      default: break;
    }
    bool_t textInput = input && input->Type != kInputTypeCheckbox && input->Type != kInputTypeRadio;
    ORCA_IOS_Input_Update(textInput ? focus : NULL, textInput ? input : NULL,
                          keyboard, input && input->Type == kInputTypePassword);
    if (!textInput) axIOSShowKeyboard(FALSE, keyboard, FALSE);
  } else {
    BOOL reload = status == LUA_OK && lua_type(_coroutine, -1) == LUA_TSTRING;
    if (status != LUA_OK) NSLog(@"ORCA: %s", lua_tostring(_coroutine, -1));
    if (reload) {
      ORCA_IOS_ClearScrollViews();
      ORCA_IOS_Input_Clear();
      ORCA_IOS_ClearAccessibility();
      lua_close(_lua);
      _lua = _coroutine = NULL;
      if (![self start]) [self stop];
    } else [self stop];
  }
  ANIM_EndFrame();
  _stepping = NO;
  if (_frameProfile.enabled) profile_frame(&_frameProfile, sender, started, resumed - resumeStarted, CACurrentMediaTime());
}

- (void)scene:(UIScene *)scene willConnectToSession:(UISceneSession *)session
      options:(UISceneConnectionOptions *)options
{
  if (options.notificationResponse) Notifications_AppleOpen(options.notificationResponse);
  // A link that launched the app, such as an emailed sign-in link, waits for Lua.
  for (UIOpenURLContext *context in options.URLContexts) Signin_AppleOpenURL(context.URL);
  if (![scene isKindOfClass:[UIWindowScene class]] || ![self start]) return;
  ANIM_SetClock(animation_time, NULL);
  _displayLink = [[CADisplayLink displayLinkWithTarget:self selector:@selector(frame:)] retain];
  // Ask for the panel's full rate on ProMotion devices; iPhones also need
  // CADisableMinimumFrameDurationOnPhone in Info.plist, or they stay at 60 Hz.
  if (@available(iOS 15.0, *)) _displayLink.preferredFrameRateRange = CAFrameRateRangeMake(80, 120, 120);
  [_displayLink addToRunLoop:[NSRunLoop mainRunLoop] forMode:NSRunLoopCommonModes];
  CFRunLoopObserverContext context = { .info = self };
  _wakeObserver = CFRunLoopObserverCreate(NULL, kCFRunLoopBeforeWaiting | kCFRunLoopAfterWaiting,
                                          true, 0, wake_display, &context);
  CFRunLoopAddObserver(CFRunLoopGetMain(), _wakeObserver, kCFRunLoopCommonModes);
}

- (void)sceneWillResignActive:(UIScene *)scene
{
  ANIM_SetPaused(TRUE);
  ORCA_IOS_ClearScrollViews();
  axPostMessageW(NULL, ID_Window_Deactivated, 0, NULL);
  _active = NO;
  _displayLink.paused = YES;
  if (_lua) { axMakeCurrentContext(); mtlFinish(); }
}

- (void)sceneDidBecomeActive:(UIScene *)scene
{
  ANIM_SetPaused(FALSE);
  axPostMessageW(NULL, ID_Window_Activated, 0, NULL);
  _active = YES;
  _displayLink.paused = NO;
}
- (void)scene:(UIScene *)scene openURLContexts:(NSSet<UIOpenURLContext *> *)contexts
{
  (void)scene;
  for (UIOpenURLContext *context in contexts) Signin_AppleOpenURL(context.URL);
}
- (void)sceneDidDisconnect:(UIScene *)scene { [self stop]; }
- (void)dealloc { [self stop]; [super dealloc]; }
@end

// Dynamic Type: the person's text size, as core.getContentSizeCategory().
static void orca_content_size(void)
{
  static struct { NSString *const *category; char const *name; } const names[] = {
    { &UIContentSizeCategoryExtraSmall, "extra-small" }, { &UIContentSizeCategorySmall, "small" },
    { &UIContentSizeCategoryMedium, "medium" }, { &UIContentSizeCategoryLarge, "large" },
    { &UIContentSizeCategoryExtraLarge, "extra-large" }, { &UIContentSizeCategoryExtraExtraLarge, "extra-extra-large" },
    { &UIContentSizeCategoryExtraExtraExtraLarge, "extra-extra-extra-large" },
    { &UIContentSizeCategoryAccessibilityMedium, "accessibility-medium" },
    { &UIContentSizeCategoryAccessibilityLarge, "accessibility-large" },
    { &UIContentSizeCategoryAccessibilityExtraLarge, "accessibility-extra-large" },
    { &UIContentSizeCategoryAccessibilityExtraExtraLarge, "accessibility-extra-extra-large" },
    { &UIContentSizeCategoryAccessibilityExtraExtraExtraLarge, "accessibility-extra-extra-extra-large" },
  };
  NSString *category = UIApplication.sharedApplication.preferredContentSizeCategory;
  char const *name = "large";
  for (size_t i = 0; i < sizeof(names) / sizeof(*names); i++)
    if ([category isEqualToString:*names[i].category]) name = names[i].name;
  core_SetContentSizeCategory(name);
}

// VoiceOver turning on, or the text size changing, repaints the screen so
// the accessibility bridge and applications see it.
static void orca_observe_accessibility(void)
{
  NSNotificationCenter *center = NSNotificationCenter.defaultCenter;
  void (^repaint)(NSNotification *) = ^(NSNotification *note) {
    if ([note.name isEqualToString:UIContentSizeCategoryDidChangeNotification]) orca_content_size();
    axPostMessageW(NULL, kEventWindowPaint, axGetSize(NULL), NULL);
  };
  for (NSString *name in @[UIAccessibilityVoiceOverStatusDidChangeNotification,
                           UIAccessibilitySwitchControlStatusDidChangeNotification,
                           UIContentSizeCategoryDidChangeNotification])
    [center addObserverForName:name object:nil queue:NSOperationQueue.mainQueue usingBlock:repaint];
}

@interface OrcaAppDelegate : UIResponder <UIApplicationDelegate>
@end

@implementation OrcaAppDelegate
- (BOOL)application:(UIApplication *)application didFinishLaunchingWithOptions:(NSDictionary *)options
{
  (void)application; (void)options;
  Notifications_AppleInitialize();
  // BGTaskScheduler needs its launch handlers before launch finishes.
  Notifications_AppleRegisterRefresh();
  orca_content_size();
  orca_observe_accessibility();
  return YES;
}
- (void)application:(UIApplication *)application didRegisterForRemoteNotificationsWithDeviceToken:(NSData *)token
{
  (void)application;
  Notifications_AppleToken(token);
}
- (void)application:(UIApplication *)application didFailToRegisterForRemoteNotificationsWithError:(NSError *)error
{
  (void)application;
  Notifications_AppleError(error);
}
- (UISceneConfiguration *)application:(UIApplication *)application
    configurationForConnectingSceneSession:(UISceneSession *)session
                                  options:(UISceneConnectionOptions *)options
{
  UISceneConfiguration *config = [[[UISceneConfiguration alloc]
      initWithName:@"ORCA" sessionRole:session.role] autorelease];
  config.delegateClass = [OrcaSceneDelegate class];
  return config;
}
@end

int main(int argc, char **argv)
{
  @autoreleasepool {
    return UIApplicationMain(argc, argv, nil, NSStringFromClass([OrcaAppDelegate class]));
  }
}
