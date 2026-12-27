#include <cstdio>
#include <cstring>

#include "assets.h"

namespace assets {

const sticky::Image *image(const char *name) {
  for (int i = 0; i < kImageCount; ++i)
    if (strcmp(kImages[i].name, name) == 0) return &kImages[i].image;
  return nullptr;
}

const sticky::Image *character(int index, const char *outfit_id) {
  if (kCharacterCount == 0) return nullptr;
  const char *who = kCharacters[index % kCharacterCount];
  char name[64];
  snprintf(name, sizeof name, "pokemon/%s/%s", who, outfit_id);
  if (const sticky::Image *img = image(name)) return img;
  snprintf(name, sizeof name, "pokemon/%s/default", who);
  return image(name);
}

}  // namespace assets
