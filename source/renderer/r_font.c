#include <ft2build.h>
#include FT_FREETYPE_H
#include FT_GLYPH_H
#include FT_ADVANCES_H
#ifdef __APPLE__
#include <CoreText/CoreText.h>
#endif

#include "r_local.h"
#include <filesystem/filesystem.h>
#include <include/renderer_font.h>

extern struct Object *FS_LoadObject(lpcString_t path);

#define FONT_ERROR(...) Con_Error("FONT: " __VA_ARGS__)

typedef enum
{
  FS_NORMAL,
  FS_BOLD,
  FS_ITALIC,
  FS_BOLD_ITALIC,
  FS_COUNT,
} FontStyle;

static bool_t T_LoadDefaultFontBase(lpcString_t base);
static void FontFamily_ReleaseFaces(struct FontFamily *family);
static struct fontface* Font_LoadStyle(lpcString_t, struct FontFamily*, FontStyle);

struct fontface
{
  FT_Face face;
  byte_t* mem;
#ifdef __APPLE__
  CTFontRef fallbackBase;
  CFStringRef language;
  CFMutableArrayRef fallbackFonts;
  CFMutableDictionaryRef fallbackGlyphs;
  bool_t fallbackTried;
#endif
};

static struct _FONTGLOBALS
{
  struct Object* defaultFontObject;
  struct FontFamily defaultFontStorage;
  struct FontFamily* defaultFont;
  bool_t defaultFontTried;
  FT_Library ft;
  unsigned faceCount;
  bool_t shutdownRequested;
} fg = { 0 };

static struct FontFamily const*
T_GetDefaultFontFamily(void)
{
  if (fg.defaultFont) return fg.defaultFont;

  lpcString_t path = CORE_FindFontFamily("default");
  if (path && T_LoadDefaultFontBase(path)) return fg.defaultFont;
  if (T_LoadDefaultFontBase("build/share/fonts/NotoSans/NotoSans")) return fg.defaultFont;
  if (T_LoadDefaultFontBase("share/fonts/NotoSans/NotoSans")) return fg.defaultFont;

  if (fg.defaultFontTried || !path) return NULL;
  fg.defaultFontTried = TRUE;
  fg.defaultFontObject = FS_LoadObject(path);
  fg.defaultFont = GetFontFamily(fg.defaultFontObject);
  return fg.defaultFont;
}

struct FontFamily const *
Font_GetDefaultFamily(void)
{
  return T_GetDefaultFontFamily();
}

void *
FontFamily_GetFace(struct FontFamily const *family, uint32_t fontStyle)
{
  if (!family) return NULL;
  if ((&family->regular)[fontStyle]) {
    return (&family->regular)[fontStyle];
  }
  FOR_LOOP(i, FS_COUNT) {
    if ((&family->regular)[i]) {
      return (&family->regular)[i];
    }
  }
  return NULL;
}

HRESULT
Font_Release(struct fontface* font)
{
#ifdef __APPLE__
  if (font->fallbackGlyphs) CFRelease(font->fallbackGlyphs);
  if (font->fallbackFonts) CFRelease(font->fallbackFonts);
  if (font->fallbackBase) CFRelease(font->fallbackBase);
  if (font->language) CFRelease(font->language);
#endif
  if (font->face) {
    FT_Done_Face(font->face);
    fg.faceCount--;
  }
  free(font->mem);
  free(font);
  if (fg.shutdownRequested && !fg.faceCount && fg.ft) {
    FT_Done_FreeType(fg.ft);
    fg.ft = NULL;
  }
  return S_OK;
}

static struct fontface*
Font_LoadFromMemory(void* buffer,
                    int fileSize,
                    struct FontFamily* family,
                    FontStyle style)
{
  if (!fg.ft && FT_Init_FreeType(&fg.ft)) {
    FONT_ERROR("Unable to initialize FreeType.");
    return NULL;
  }

  byte_t* mem = ZeroAlloc(fileSize);
  memcpy(mem, buffer, fileSize);

  struct fontface* fontface = ZeroAlloc(sizeof(*fontface));
  if (FT_New_Memory_Face(fg.ft, mem, fileSize, 0, &fontface->face)) {
    FONT_ERROR("Unable to initialize FreeType font");
    free(fontface);
    free(mem);
    return NULL;
  }

  fg.shutdownRequested = FALSE;
  fg.faceCount++;
  fontface->mem = mem;
  SafeDelete((&family->regular)[style], Font_Release);
  (&family->regular)[style] = fontface;

  return fontface;
}

// Glyph rasterization sizes the face in pixels: `scale` is pixels per font unit.
static void
Face_SetScale(struct fontface* face, float scale)
{
  FT_Set_Char_Size(face->face, 0,
                   (FT_F26Dot6)lroundf(scale * face->face->units_per_EM * 64.0f),
                   72, 72);
}

int
FontFace_GetMetrics(struct fontface* face,
                    float logical_height,
                    float device_scale,
                    struct font_metrics* metrics)
{
  if (!face || !metrics || logical_height <= 0 || device_scale <= 0) return FALSE;
  FT_Face const f = face->face;
  // FontSize specifies the em, not ascent minus descent.
  float const device_height = logical_height * device_scale;
  metrics->raster_scale = device_height / f->units_per_EM;
  metrics->ascender = (int)ceilf(f->ascender * metrics->raster_scale);
  metrics->descender = (int)floorf(f->descender * metrics->raster_scale);
  metrics->height = metrics->ascender - metrics->descender;
  metrics->underline_position = (int)floorf(f->descender * metrics->raster_scale * 0.5f);
  FT_Fixed space_advance = 0;
  FT_Get_Advance(f, FT_Get_Char_Index(f, ' '), FT_LOAD_NO_SCALE, &space_advance);
  metrics->space_advance = (int32_t)lroundf(space_advance * metrics->raster_scale * 65536.0f);
  return TRUE;
}

#ifdef __APPLE__
// Native glyph tokens carry a fallback font slot above the 16-bit CGGlyph.
#define FONT_NATIVE_GLYPH UINT32_C(0x80000000)

static bool_t
Font_IsCJK(uint32_t code)
{
  return (code >= 0x1100 && code <= 0x11ff) || (code >= 0x2e80 && code <= 0x9fff) ||
         (code >= 0xa960 && code <= 0xa97f) || (code >= 0xac00 && code <= 0xd7ff) ||
         (code >= 0xf900 && code <= 0xfaff) || (code >= 0xfe10 && code <= 0xfe4f) ||
         (code >= 0xff00 && code <= 0xffef) || (code >= 0x16fe0 && code <= 0x16fff) ||
         (code >= 0x1aff0 && code <= 0x1b16f) || (code >= 0x20000 && code <= 0x323af);
}

static uint32_t
Font_FindNativeGlyph(struct fontface* face, uint32_t code)
{
  UniChar chars[2];
  CFIndex length = 1;
  if (code <= 0xffff) chars[0] = (UniChar)code;
  else {
    if (!CFStringGetSurrogatePairForLongCharacter(code, chars)) return 0;
    length = 2;
  }

  CFStringRef text = CFStringCreateWithCharacters(NULL, chars, length);
  if (!text) return 0;
  CTFontRef font = CTFontCreateForStringWithLanguage(face->fallbackBase, text,
                                                     CFRangeMake(0, length), face->language);
  CFRelease(text);
  if (!font) return 0;

  CGGlyph glyphs[2] = {0};
  CFStringRef name = CTFontCopyPostScriptName(font);
  // LastResort maps unsupported characters to generic script symbols.
  bool_t usable = name && !CFStringHasSuffix(name, CFSTR("LastResort")) &&
                  !(CTFontGetSymbolicTraits(font) & kCTFontColorGlyphsTrait) &&
                  CTFontGetGlyphsForCharacters(font, chars, glyphs, length) && glyphs[0];
  if (name) CFRelease(name);
  uint32_t token = 0;
  if (usable) {
    CFIndex count = CFArrayGetCount(face->fallbackFonts);
    CFIndex slot = CFArrayGetFirstIndexOfValue(face->fallbackFonts, CFRangeMake(0, count), font);
    if (slot == kCFNotFound && count < 0x7fff) {
      CFArrayAppendValue(face->fallbackFonts, font);
      slot = count;
    }
    if (slot != kCFNotFound) token = FONT_NATIVE_GLYPH | ((uint32_t)slot << 16) | glyphs[0];
  }
  CFRelease(font);
  return token;
}

static uint32_t
Font_GetNativeGlyph(struct fontface* face, uint32_t code)
{
  if (!face->fallbackTried) {
    face->fallbackTried = TRUE;
    face->language = CFStringCreateWithCString(NULL, core_GetPreferredLanguage(), kCFStringEncodingUTF8);
    CTFontUIFontType style = face->face->style_flags & FT_STYLE_FLAG_BOLD
                            ? kCTFontUIFontEmphasizedSystem : kCTFontUIFontSystem;
    face->fallbackBase = CTFontCreateUIFontForLanguage(style, 16, face->language);
    face->fallbackFonts = CFArrayCreateMutable(NULL, 0, &kCFTypeArrayCallBacks);
    face->fallbackGlyphs = CFDictionaryCreateMutable(NULL, 0, NULL, NULL);
  }
  if (!face->fallbackBase || !face->fallbackFonts || !face->fallbackGlyphs) return 0;

  // This dictionary contains integer keys and values, with UINT32_MAX for a miss.
  const void *key = (const void *)(uintptr_t)code;
  uint32_t token = (uint32_t)(uintptr_t)CFDictionaryGetValue(face->fallbackGlyphs, key);
  if (token) return token == UINT32_MAX ? 0 : token;
  token = Font_FindNativeGlyph(face, code);
  CFDictionarySetValue(face->fallbackGlyphs, key, (const void *)(uintptr_t)(token ? token : UINT32_MAX));
  return token;
}

static CTFontRef
Font_NativeGlyphFont(struct fontface* face, uint32_t glyph)
{
  return (CTFontRef)CFArrayGetValueAtIndex(face->fallbackFonts, (glyph & ~FONT_NATIVE_GLYPH) >> 16);
}

static CGFloat
Font_NativeGlyphScale(struct fontface* face, CTFontRef font, float scale)
{
  return scale * face->face->units_per_EM / CTFontGetSize(font);
}

static int
Font_LoadNativeGlyph(struct fontface* face, uint32_t glyph, float scale,
                     struct font_glyph* output, bool_t rasterize)
{
  CTFontRef font = Font_NativeGlyphFont(face, glyph);
  CGFloat const factor = Font_NativeGlyphScale(face, font, scale);
  CGAffineTransform transform = CGAffineTransformMakeScale(factor, factor);
  CGPathRef path = CTFontCreatePathForGlyph(font, (CGGlyph)glyph, &transform);
  if (!path) return FALSE;

  CGRect box = CGRectIntegral(CGPathGetPathBoundingBox(path));
  if (CGRectIsEmpty(box)) {
    CGPathRelease(path);
    return FALSE;
  }
  output->width = (int)CGRectGetWidth(box);
  output->height = (int)CGRectGetHeight(box);
  output->xoff = (int)CGRectGetMinX(box);
  output->yoff = -(int)CGRectGetMaxY(box);

  if (!rasterize) {
    CGPathRelease(path);
    return TRUE;
  }

  byte_t *bitmap = calloc((size_t)output->width, output->height);
  CGColorSpaceRef gray = CGColorSpaceCreateDeviceGray();
  CGContextRef context = bitmap && gray
    ? CGBitmapContextCreate(bitmap, output->width, output->height, 8,
                             output->width, gray, kCGImageAlphaNone)
    : NULL;
  if (gray) CGColorSpaceRelease(gray);
  if (!context) {
    free(bitmap);
    CGPathRelease(path);
    return FALSE;
  }
  CGContextTranslateCTM(context, -CGRectGetMinX(box), -CGRectGetMinY(box));
  CGContextSetGrayFillColor(context, 1, 1);
  CGContextAddPath(context, path);
  CGContextFillPath(context);
  CGContextRelease(context);
  CGPathRelease(path);
  output->bitmap = bitmap;
  return TRUE;
}
#endif

uint32_t
FontFace_GetGlyphIndex(struct fontface* face, uint32_t codepoint)
{
  if (!face) return 0;
  uint32_t glyph = FT_Get_Char_Index(face->face, codepoint);
#ifdef __APPLE__
  if (!glyph && Font_IsCJK(codepoint)) return Font_GetNativeGlyph(face, codepoint);
#endif
  return glyph;
}

int32_t
FontFace_GetGlyphAdvance(struct fontface* face, uint32_t glyph, float scale)
{
  FT_Fixed advance = 0;
  if (!face || !glyph) return 0;
#ifdef __APPLE__
  if (glyph & FONT_NATIVE_GLYPH) {
    CTFontRef font = Font_NativeGlyphFont(face, glyph);
    CGGlyph native = (CGGlyph)glyph;
    double width = CTFontGetAdvancesForGlyphs(font, kCTFontOrientationHorizontal, &native, NULL, 1);
    return (int32_t)lround(width * Font_NativeGlyphScale(face, font, scale) * 65536.0);
  }
#endif
  if (FT_Get_Advance(face->face, glyph, FT_LOAD_NO_SCALE, &advance)) return 0;
  return (int32_t)lroundf(advance * scale * 65536.0f);
}

int32_t
FontFace_GetGlyphKerning(struct fontface* face,
                         uint32_t left,
                         uint32_t right,
                         float scale)
{
  FT_Vector kern = { 0, 0 };
  if (!face || !left || !right) return 0;
#ifdef __APPLE__
  if ((left | right) & FONT_NATIVE_GLYPH) return 0;
#endif
  if (FT_Get_Kerning(face->face, left, right, FT_KERNING_UNSCALED, &kern)) return 0;
  return (int32_t)lroundf(kern.x * scale * 65536.0f);
}

int
FontFace_GetGlyphBounds(struct fontface* face,
                        uint32_t glyph,
                        float scale,
                        struct font_glyph* output)
{
  if (!face || !glyph || !output) return FALSE;
  memset(output, 0, sizeof(*output));
#ifdef __APPLE__
  if (glyph & FONT_NATIVE_GLYPH) return Font_LoadNativeGlyph(face, glyph, scale, output, FALSE);
#endif
  Face_SetScale(face, scale);
  if (FT_Load_Glyph(face->face, glyph, FT_LOAD_DEFAULT)) return FALSE;
  FT_Glyph image;
  if (FT_Get_Glyph(face->face->glyph, &image)) return FALSE;
  FT_BBox box;
  FT_Glyph_Get_CBox(image, FT_GLYPH_BBOX_PIXELS, &box);
  FT_Done_Glyph(image);
  output->xoff = (int)box.xMin;
  output->yoff = -(int)box.yMax;
  output->width = (int)(box.xMax - box.xMin);
  output->height = (int)(box.yMax - box.yMin);
  return output->width > 0 && output->height > 0;
}

int
FontFace_RenderGlyph(struct fontface* face,
                     uint32_t glyph,
                     float scale,
                     struct font_glyph* output)
{
  if (!face || !glyph || !output) return FALSE;
  memset(output, 0, sizeof(*output));
#ifdef __APPLE__
  if (glyph & FONT_NATIVE_GLYPH) return Font_LoadNativeGlyph(face, glyph, scale, output, TRUE);
#endif
  Face_SetScale(face, scale);
  if (FT_Load_Glyph(face->face, glyph, FT_LOAD_DEFAULT) ||
      FT_Render_Glyph(face->face->glyph, FT_RENDER_MODE_NORMAL)) {
    return FALSE;
  }
  FT_Bitmap const* bitmap = &face->face->glyph->bitmap;
  if (!bitmap->width || !bitmap->rows || bitmap->pitch < 0) return FALSE;
  output->bitmap = malloc((size_t)bitmap->width * bitmap->rows);
  if (!output->bitmap) return FALSE;
  for (unsigned row = 0; row < bitmap->rows; row++) {
    memcpy(output->bitmap + (size_t)row * bitmap->width,
           bitmap->buffer + (size_t)row * bitmap->pitch,
           bitmap->width);
  }
  output->width = (int)bitmap->width;
  output->height = (int)bitmap->rows;
  output->xoff = face->face->glyph->bitmap_left;
  output->yoff = -face->face->glyph->bitmap_top;
  return TRUE;
}

void
FontFace_FreeGlyph(struct font_glyph* glyph)
{
  if (!glyph) return;
  free(glyph->bitmap);
  glyph->bitmap = NULL;
}

static void
FontFamily_ReleaseFaces(struct FontFamily *family)
{
  SafeDelete(family->regular, Font_Release);
  SafeDelete(family->bold, Font_Release);
  SafeDelete(family->italic, Font_Release);
  SafeDelete(family->bolditalic, Font_Release);
}

static bool_t
T_LoadDefaultFontBase(lpcString_t base)
{
  path_t regular = {0};
  path_t bold = {0};
  path_t italic = {0};
  path_t bolditalic = {0};
  snprintf(regular, sizeof(regular), "%s-Regular.ttf", base);
  if (!FS_FileExists(regular)) return FALSE;

  snprintf(bold, sizeof(bold), "%s-Bold.ttf", base);
  snprintf(italic, sizeof(italic), "%s-Italic.ttf", base);
  snprintf(bolditalic, sizeof(bolditalic), "%s-BoldItalic.ttf", base);

  Font_LoadStyle(regular, &fg.defaultFontStorage, FS_NORMAL);
  if (FS_FileExists(bold)) Font_LoadStyle(bold, &fg.defaultFontStorage, FS_BOLD);
  if (FS_FileExists(italic)) Font_LoadStyle(italic, &fg.defaultFontStorage, FS_ITALIC);
  if (FS_FileExists(bolditalic)) Font_LoadStyle(bolditalic, &fg.defaultFontStorage, FS_BOLD_ITALIC);

  if (fg.defaultFontStorage.regular) {
    fg.defaultFont = &fg.defaultFontStorage;
    return TRUE;
  }
  FontFamily_ReleaseFaces(&fg.defaultFontStorage);
  return FALSE;
}

void
Font_Shutdown(void)
{
  extern void Emoji_Shutdown(void);
  Emoji_Shutdown();
  if (fg.defaultFontObject) {
    OBJ_ReleaseRef(fg.defaultFontObject);
    fg.defaultFontObject = NULL;
  }
  FontFamily_ReleaseFaces(&fg.defaultFontStorage);
  fg.defaultFont = NULL;
  fg.defaultFontTried = FALSE;

  fg.shutdownRequested = TRUE;
  if (fg.ft && !fg.faceCount) {
    FT_Done_FreeType(fg.ft);
    fg.ft = NULL;
  }
}

static struct fontface*
Font_LoadStyle(lpcString_t szFileName,
               struct FontFamily* pFontFamily,
               FontStyle style)
{
  struct file* pFile = FS_LoadFile(szFileName);
  if (pFile) {
    struct fontface *face = Font_LoadFromMemory(pFile->data, pFile->size,
                                                pFontFamily, style);
    FS_FreeFile(pFile);
    if (!face) Con_Error("FONT: Failed to load font face from '%s'", szFileName);
    return face;
  }
  Con_Error("FONT: Failed to load font file '%s'", szFileName);
  return NULL;
}

struct fontface*
Font_Load(lpcString_t szFileName, struct FontFamily* pFontFamily)
{
  return Font_LoadStyle(szFileName, pFontFamily, FS_NORMAL);
}

static lpcString_t
Font_ResolvePath(struct Object *object, lpcString_t path, path_t resolved)
{
  lpcString_t source = OBJ_GetSourceFile(object);
  lpcString_t slash;
  if (!path || !*path) return path;
  if (FS_FileExists(path)) return path;
  if (!source || !*source) return path;
  slash = strrchr(source, '/');
  if (!slash) return path;
  size_t dir_len = (size_t)(slash - source);
  if (dir_len + 1 + strlen(path) >= sizeof(path_t)) return path;
  memcpy(resolved, source, dir_len);
  resolved[dir_len] = '/';
  strcpy(resolved + dir_len + 1, path);
  return FS_FileExists(resolved) ? resolved : path;
}

// FontFamily_Start
HANDLER(FontFamily, Object, Start) {
  if (pFontFamily->Regular && *pFontFamily->Regular) {
    path_t resolved = {0};
    Font_LoadStyle(Font_ResolvePath(hObject, pFontFamily->Regular, resolved), pFontFamily, FS_NORMAL);
  }
  if (pFontFamily->Bold && *pFontFamily->Bold) {
    path_t resolved = {0};
    Font_LoadStyle(Font_ResolvePath(hObject, pFontFamily->Bold, resolved), pFontFamily, FS_BOLD);
  }
  if (pFontFamily->Italic && *pFontFamily->Italic) {
    path_t resolved = {0};
    Font_LoadStyle(Font_ResolvePath(hObject, pFontFamily->Italic, resolved), pFontFamily, FS_ITALIC);
  }
  if (pFontFamily->BoldItalic && *pFontFamily->BoldItalic) {
    path_t resolved = {0};
    Font_LoadStyle(Font_ResolvePath(hObject, pFontFamily->BoldItalic, resolved), pFontFamily, FS_BOLD_ITALIC);
  }
  return TRUE;
}

// FontFamily_Destroy
HANDLER(FontFamily, Object, Destroy) {
  FontFamily_ReleaseFaces(pFontFamily);
  return TRUE;
}
