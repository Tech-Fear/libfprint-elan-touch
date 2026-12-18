/* Native matcher boundary for a future libfprint touch driver. LGPL-2.1-or-later. */
#define ELAN_TOUCH_NO_MULTI_STANDALONE
#include "multi_match.cpp"
#include "matcher.h"
#include <cmath>

extern "C" int elan_touch_match(const float *views, size_t view_count, const float *probe,
                                const float *ridge_pattern, const float *detail_pattern,
                                ElanTouchMatch *result) {
  constexpr size_t pixels=80*80;
  if (!views || !probe || !result || view_count<1 || view_count>64 ||
      (ridge_pattern==nullptr)!=(detail_pattern==nullptr)) return -1;
  const auto finite=[](const float *data,size_t length) {
    for(size_t i=0;i<length;++i)if(!std::isfinite(data[i]))return false;
    return true;
  };
  if(!finite(views,view_count*pixels)||!finite(probe,pixels)||
     (ridge_pattern&&(!finite(ridge_pattern,pixels)||!finite(detail_pattern,pixels))))return -1;
  try {
    std::vector<elan_touch::Image> images;
    images.reserve(view_count);
    for(size_t i=0;i<view_count;++i)
      images.emplace_back(80,80,const_cast<float *>(views+i*pixels));
    const elan_touch::Image probe_image(80,80,const_cast<float *>(probe));
    const elan_touch::Image ridge= ridge_pattern ? elan_touch::Image(80,80,const_cast<float *>(ridge_pattern)) : elan_touch::Image();
    const elan_touch::Image detail= detail_pattern ? elan_touch::Image(80,80,const_cast<float *>(detail_pattern)) : elan_touch::Image();
    const auto match=elan_touch::match_views(images,probe_image,ridge,detail);
    if(match.view<0 || !std::isfinite(match.match.z))return -2;
    *result={match.match.z,match.match.r,match.match.overlap,
             match.match.dx,match.match.dy,match.match.angle,match.view};
    return 0;
  } catch (...) {
    return -2;
  }
}
