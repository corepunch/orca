#include <source/core/core_local.h>
#include <source/core/animation.h>
#include <math.h>

// tangentMode == 0 means cubic bezier (Unity default); any other value uses linear.
#define TANGENT_MODE_BEZIER 0

// Small time delta (seconds) used to detect rising/falling edge for bool properties.
#define BOOL_EDGE_DELTA 0.001f

// Look up a clip by name from the player's Clips array. Returns NULL if not found.
static struct AnimationClip *find_clip_by_name(struct AnimationPlayer const *p, const char *name) {
    if (!name || !name[0] || !p->Clips) return NULL;
    for (int32_t i = 0; i < p->NumClips; i++) {
        if (p->Clips[i].Name && strcmp(p->Clips[i].Name, name) == 0)
            return p->Clips[i].Clip;
    }
    return NULL;
}

// Internal: evaluate one component of a Keyframe array at the given time.

static float vec4_get(struct vec4 const *v, int i) {
    switch (i) {
        case 0: return v->x;
        case 1: return v->y;
        case 2: return v->z;
        case 3: return v->w;
        default: return 0.0f;
    }
}

static float keyframe_evaluate(struct Keyframe const *kf, int n, float time, int xyzw) {
    if (!kf || n == 0) return 0.0f;

    if (time <= kf[0].time)     return vec4_get(&kf[0].value, xyzw);
    if (time >= kf[n-1].time)   return vec4_get(&kf[n-1].value, xyzw);

    for (int i = 0, j = 1; j < n; i++, j++) {
        struct Keyframe const *a = &kf[i];
        struct Keyframe const *b = &kf[j];
        if (b->time >= time) {
            float dt = b->time - a->time;
            // Guard against degenerate (zero or negative) segments to avoid INF/NaN.
            if (dt <= 0.0f) return vec4_get(&b->value, xyzw);
            float t  = (time - a->time) / dt;
            float v0 = vec4_get(&a->value,     xyzw);
            float v1 = vec4_get(&b->value,     xyzw);
            float m0 = vec4_get(&a->outSlope,  xyzw);
            float m1 = vec4_get(&b->inSlope,   xyzw);
            float w0 = vec4_get(&a->outWeight, xyzw);
            float w1 = vec4_get(&b->inWeight,  xyzw);
            float h0 = v0 + m0 * w0 * dt;
            float h1 = v1 - m1 * w1 * dt;
            // Use cubic bezier for the default tangent mode; linear otherwise.
            if (a->tangentMode == TANGENT_MODE_BEZIER) {
                float u  = 1.0f - t;
                float tt = t * t;
                float uu = u * u;
                return uu*u*v0 + 3.0f*uu*t*h0 + 3.0f*u*tt*h1 + tt*t*v1;
            } else {
                return LERP(v0, v1, t);
            }
        }
    }
    return vec4_get(&kf[0].value, xyzw);
}

// Capture each property once per run. Resolve its path again on restoration
// so removal or replacement of a target cannot leave a dangling object.
struct playback_origin {
    struct playback_origin *next;
    char *path;
    uint32_t target, identifier;
    size_t size;
    union { float components[4]; double scalar; int32_t integer; uint32_t natural; } value;
};

static struct playback_origin *
PlaybackOrigin(struct AnimationPlayer *player, struct Object *target, char const *path, struct Property *property)
{
    uint32_t unique = OBJ_GetUniqueID(target), id = PROP_GetLongIdentifier(property);
    for (struct playback_origin *it = player->_origins; it; it = it->next)
        if (it->target == unique && it->identifier == id) return it;
    void const *initial = PROP_GetValue(property);
    if (!initial) return NULL;
    struct playback_origin *origin = calloc(1, sizeof(*origin));
    if (!origin) return NULL;
    if (path && *path) origin->path = strdup(path);
    origin->target = unique;
    origin->identifier = id;
    origin->size = PROP_GetSize(property);
    memcpy(&origin->value, initial, origin->size);
    origin->next = player->_origins;
    player->_origins = origin;
    return origin;
}

static void
FinishPlayback(struct Object *object, struct AnimationPlayer *player, bool_t restore)
{
    struct playback_origin *it = player->_origins;
    player->_origins = NULL;
    while (it) {
        struct playback_origin *next = it->next;
        if (restore) {
            struct Object *target = it->path ? OBJ_FindByPath(object, it->path) : object;
            if (target && OBJ_GetUniqueID(target) == it->target) {
                struct Property *property = OBJ_FindLongProperty(target, it->identifier);
                if (property && PROP_GetSize(property) == it->size)
                    PROP_SetValue(property, &it->value);
            }
        }
        free(it->path);
        free(it);
        it = next;
    }
}

static bool_t
CanApplyCurve(struct Property *property)
{
    struct PropertyType const *desc = PROP_GetDesc(property);
    if (desc->IsArray || desc->IsPointer || desc->IsReadOnly) return FALSE;
    size_t size = PROP_GetSize(property);
    switch (PROP_GetType(property)) {
        case kDataTypeBool: return size == sizeof(bool_t);
        case kDataTypeInt: return size == sizeof(int32_t);
        case kDataTypeFloat: return size == sizeof(float) || size == sizeof(double);
        case kDataTypeColor: return size == 4 * sizeof(float);
        case kDataTypeStruct:
            return size <= 4 * sizeof(float) && desc->TypeString &&
                (!strcmp(desc->TypeString, "Vector2D") || !strcmp(desc->TypeString, "Vector3D") ||
                 !strcmp(desc->TypeString, "Vector4D"));
        default: return FALSE;
    }
}

// Apply every AnimationCurve of the clip to its target at the given time.
static void apply_clip(struct Object *hObject, struct AnimationClip *clip, float time,
                       struct AnimationPlayer *player) {
    struct Object *clipObj = CMP_GetObject(clip);
    if (!clipObj) return;
    FOR_EACH_OBJECT(child, clipObj) {
        struct AnimationCurve *curve = GetAnimationCurve(child);
        if (!curve) continue;
        if (!curve->Keyframes || curve->NumKeyframes == 0) continue;
        if (!curve->Property || !curve->Property[0]) continue;

        struct Object *target = (curve->Path && curve->Path[0])
            ? OBJ_FindByPath(hObject, curve->Path)
            : hObject;
        if (!target) continue;

        struct Property *property = OBJ_FindShortProperty(target, fnv1a32(curve->Property));
        if (!property || !CanApplyCurve(property)) continue;

        struct playback_origin *origin = player ? PlaybackOrigin(player, target, curve->Path, property) : NULL;
        bool_t relative = origin && player->RelativePlayback;
        float value[4];
        for (int i = 0; i < 4; i++) {
            value[i] = keyframe_evaluate(curve->Keyframes, curve->NumKeyframes, time, i);
        }

        if (PROP_GetType(property) == kDataTypeBool) {
            float prev = keyframe_evaluate(
                curve->Keyframes, curve->NumKeyframes, time - BOOL_EDGE_DELTA, 0);
            // Treat a rising edge (prev < current) differently from steady/falling.
            if (prev < value[0]) {
                value[0] = (value[0] >= 1.0f) ? 1.0f : 0.0f;
            } else {
                value[0] = (value[0] > 0.0f) ? 1.0f : 0.0f;
            }
            bool_t flag = value[0] != 0;
            PROP_SetValue(property, &flag);
        } else if (PROP_GetType(property) == kDataTypeInt) {
            if (PROP_GetDesc(property)->IsUnsigned) {
                double number = (relative ? origin->value.natural : 0) + (double)value[0];
                uint32_t result = (uint32_t)round(fmax(0, fmin(UINT32_MAX, number)));
                PROP_SetValue(property, &result);
            } else {
                double number = (relative ? origin->value.integer : 0) + (double)value[0];
                int32_t result = (int32_t)round(fmax(INT32_MIN, fmin(INT32_MAX, number)));
                PROP_SetValue(property, &result);
            }
        } else if (PROP_GetType(property) == kDataTypeFloat && PROP_GetSize(property) == sizeof(double)) {
            double result = (relative ? origin->value.scalar : 0) + value[0];
            PROP_SetValue(property, &result);
        } else {
            if (relative)
                for (size_t i = 0; i < origin->size / sizeof(float); i++) value[i] += origin->value.components[i];
            PROP_SetValue(property, value);
        }
    }
}

static char const *
PlayerName(struct Object *object, struct AnimationPlayer *player)
{
    return player->PlayerName && *player->PlayerName ? player->PlayerName : OBJ_GetName(object);
}

static bool_t
PlayerMatches(struct Object *object, struct AnimationPlayer *player, char const *name)
{
    char const *actual = PlayerName(object, player);
    return !name || !*name || (actual && !strcmp(name, actual));
}

static bool_t
PlayerReverse(struct AnimationPlayer *player)
{
    return (player->PlaybackMode == kPlaybackModeReverse) ^
           (player->_playMode == kPlaybackModeReverse) ^ (player->Speed < 0);
}

static void
PlayerStop(struct Object *object, struct AnimationPlayer *player)
{
    if (!player->Playing && !player->_paused) return;
    player->Playing = player->_paused = player->_clockPrimed = FALSE;
    player->CurrentTime = player->Clip ? player->Clip->StartTime : 0;
    FinishPlayback(object, player, TRUE);
    _SendMessage(object, AnimationPlayer, Stopped, .SourceName = PlayerName(object, player));
}

static void
PlayerStart(struct Object *object, struct AnimationPlayer *player,
            struct AnimationPlayer_PlayEventArgs const *args)
{
    FinishPlayback(object, player, FALSE);
    player->_playMode = args ? args->PlaybackMode : kPlaybackModeNormal;
    player->_playScale = args && args->DurationScale > 0 ? args->DurationScale : 1;
    player->_playRepeats = args && args->RepeatCount ? args->RepeatCount : 1;
    player->_cycles = 0;
    player->_returning = player->_paused = player->_clockPrimed = FALSE;
    struct AnimationClip *clip = player->Clip;
    player->CurrentTime = clip ? (PlayerReverse(player) ? clip->StopTime : clip->StartTime) : 0;
    player->Playing = TRUE;
    OBJ_RequestAnimate(object);
    _SendMessage(object, AnimationPlayer, Started, .SourceName = PlayerName(object, player));
}

HANDLER(AnimationPlayer, Object, Start) {
    struct AnimationClip *clip = pAnimationPlayer->Clip;
    struct Property *time = OBJ_FindLongProperty(hObject, ID_AnimationPlayer_CurrentTime);
    if (pAnimationPlayer->AutoplayEnabled || pAnimationPlayer->Playing) {
        PlayerStart(hObject, pAnimationPlayer, NULL);
    } else if (clip && time && PROP_HasProgram(time)) {
        // A bound zero may not emit PropertyChanged, but still owns the initial pose.
        apply_clip(hObject, clip, *(float const *)PROP_GetValue(time), NULL);
    } else if (clip) {
        pAnimationPlayer->CurrentTime = PlayerReverse(pAnimationPlayer) ? clip->StopTime : clip->StartTime;
    }
    return FALSE;
}

HANDLER(AnimationPlayer, Object, Animate) {
    struct AnimationPlayer *player = pAnimationPlayer;
    struct AnimationClip *clip = player->Clip;
    if (!player->Playing || !clip) {
        player->_clockPrimed = FALSE;
        return FALSE;
    }
    uint32_t now = ANIM_GetTime();
    uint32_t elapsed = player->_clockPrimed ? now - player->_prevRealtime : 0;
    player->_prevRealtime = now;
    player->_clockPrimed = TRUE;
    double span = (double)clip->StopTime - clip->StartTime;
    bool_t reverse = PlayerReverse(player);
    bool_t ping = clip->Mode == kAnimationModePingPong ||
        player->PlaybackMode == kPlaybackModePingPong || player->_playMode == kPlaybackModePingPong;
    bool_t loop = clip->Mode == kAnimationModeLoop || clip->Mode == kAnimationModePingPong ||
        player->Looping || player->RepeatCount < 0 || player->_playRepeats < 0;
    double scale = (player->DurationScale > 0 ? player->DurationScale : 1) *
                   (player->_playScale > 0 ? player->_playScale : 1);
    double travel = elapsed * fabs(player->Speed) / (1000.0 * scale);
    double position = reverse ? clip->StopTime - player->CurrentTime : player->CurrentTime - clip->StartTime;
    double period = ping ? 2 * span : span;
    if (ping && player->_returning) position = period - position;
    position = fmax(0, position + travel);
    // Keep the overshoot, including across several cycles during a single frame.
    double passes = span > 0 ? floor(position / period) : 0;
    double total = (double)MAX(1, player->RepeatCount) * MAX(1, player->_playRepeats);
    bool_t done = span <= 0 || (!loop && player->_cycles + passes >= total);
    if (done) {
        position = ping || span <= 0 ? 0 : span;
        player->Playing = player->_clockPrimed = FALSE;
    } else {
        if (!loop) player->_cycles += (uint32_t)passes;
        position = fmod(position, period);
        player->_returning = ping && position >= span;
        if (player->_returning) position = period - position;
        OBJ_RequestAnimate(hObject);
    }
    player->CurrentTime = reverse ? clip->StopTime - position : clip->StartTime + position;
    apply_clip(hObject, clip, player->CurrentTime, player);
    if (done) {
        FinishPlayback(hObject, player, player->RestoreOriginalValuesAfterPlayback);
        _SendMessage(hObject, AnimationPlayer, Completed, .SourceName = PlayerName(hObject, player));
    }
    return TRUE;
}

HANDLER(AnimationPlayer, Object, Release) {
    FinishPlayback(hObject, pAnimationPlayer, FALSE);
    return FALSE;
}

// AnimationPlayer_PropertyChanged
// Scrubbing: writing CurrentTime while the player is not playing poses the
// targets at that time, so a clip can be driven by a value instead of the clock.
HANDLER(AnimationPlayer, Object, PropertyChanged) {
    if (!pPropertyChanged || !pPropertyChanged->Property) return FALSE;
    if (PROP_GetLongIdentifier(pPropertyChanged->Property) != ID_AnimationPlayer_CurrentTime) return FALSE;
    if (pAnimationPlayer->Playing || !pAnimationPlayer->Clip) return FALSE;
    apply_clip(hObject, pAnimationPlayer->Clip, pAnimationPlayer->CurrentTime, NULL);
    return FALSE;
}

HANDLER(AnimationPlayer, AnimationPlayer, Play) {
    if (pPlay && !PlayerMatches(hObject, pAnimationPlayer, pPlay->TargetName)) return FALSE;
    PlayerStop(hObject, pAnimationPlayer);
    struct AnimationClip *named = pPlay ? find_clip_by_name(pAnimationPlayer, pPlay->Name) : NULL;
    if (named && named != pAnimationPlayer->Clip) {
        struct Object *selected = CMP_GetObject(named);
        PROP_SetValue(OBJ_FindLongProperty(hObject, ID_AnimationPlayer_Clip), &selected);
    }
    PlayerStart(hObject, pAnimationPlayer, pPlay);
    return FALSE;
}

HANDLER(AnimationPlayer, AnimationPlayer, Resume) {
    if (pResume && !PlayerMatches(hObject, pAnimationPlayer, pResume->TargetName)) return FALSE;
    if (pAnimationPlayer->_paused) {
        pAnimationPlayer->Playing = TRUE;
        pAnimationPlayer->_paused = pAnimationPlayer->_clockPrimed = FALSE;
        OBJ_RequestAnimate(hObject);
    } else if (!pAnimationPlayer->Playing) {
        PlayerStart(hObject, pAnimationPlayer, NULL);
    }
    return FALSE;
}

HANDLER(AnimationPlayer, AnimationPlayer, Stop) {
    if (!pStop || PlayerMatches(hObject, pAnimationPlayer, pStop->TargetName))
        PlayerStop(hObject, pAnimationPlayer);
    return FALSE;
}

HANDLER(AnimationPlayer, AnimationPlayer, Pause) {
    if (pPause && !PlayerMatches(hObject, pAnimationPlayer, pPause->TargetName)) return FALSE;
    if (pAnimationPlayer->Playing) {
        pAnimationPlayer->Playing = pAnimationPlayer->_clockPrimed = FALSE;
        pAnimationPlayer->_paused = TRUE;
    }
    return FALSE;
}
