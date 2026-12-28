#ifndef __ORCA_GEOMETRY_H__
#define __ORCA_GEOMETRY_H__

#include <include/orca.h>

enum GeoPathInterpolation {
  kGeoPathLinear,
  kGeoPathCatmullRom,
};

/* A sampled path with cumulative arc lengths. Smooth control paths are
   flattened when initialized. Sampling uses a binary search by distance. */
struct GeoPath {
  struct vec3* points;
  float* cumulative;
  size_t count;
  float length;
  bool_t looping;
};

ORCA_API bool_t GeoPath_Init(struct GeoPath*, struct vec3 const*, size_t,
                             enum GeoPathInterpolation, bool_t looping,
                             uint32_t subdivisions);
ORCA_API void GeoPath_Destroy(struct GeoPath*);
ORCA_API struct vec3 GeoPath_Sample(struct GeoPath const*, float distance,
                                    bool_t wrap, bool_t extend);

#endif
