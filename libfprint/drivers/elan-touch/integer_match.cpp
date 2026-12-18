/* Integer-pixel pose search, kept separate from live authentication.
 * Reference: mmhanda/elan-touch elantouch/match.py, LGPL-2.1-or-later.
 */
#include "bands.hpp"
#include <algorithm>
#include <opencv2/imgproc.hpp>
#include <opencv2/geometry/2d.hpp>
#include <vector>

namespace elan_touch {
constexpr int fft_side = 128;
constexpr float min_overlap = 0.30f * side * side + 0.001f;
constexpr float effective_pixels = 7.0f;
using Complex = cv::Mat_<cv::Vec2f>;
struct Candidate { float z, r, overlap; int angle, x, y; };
struct Proposal { float evidence; int angle, x, y; };

Complex spectrum(const Image &image) {
  Image padded = Image::zeros(fft_side, fft_side);
  image.copyTo(padded(cv::Rect(0, 0, side, side)));
  Complex result;
  cv::dft(padded, result, cv::DFT_COMPLEX_OUTPUT);
  return result;
}

Image correlate(const Complex &a, const Complex &b) {
  Complex product;
  cv::mulSpectrums(a, b, product, 0, true);
  Image result;
  cv::dft(product, result, cv::DFT_INVERSE | cv::DFT_REAL_OUTPUT | cv::DFT_SCALE);
  return result;
}

Image rotate(const Image &image, int angle, int interpolation) {
  Image result;
  cv::warpAffine(image, result, cv::getRotationMatrix2D(cv::Point2f(40, 40), angle, 1.0),
                 cv::Size(side, side), interpolation, cv::BORDER_CONSTANT);
  return result;
}

Image prepared_ridge(const Image &src, const Image &pattern) {
  auto band=ridge_band(src);
  return pattern.empty() ? band : remove_fixed_pattern(band,pattern);
}
Image prepared_detail(const Image &src, const Image &pattern) {
  auto band=detail_band(src);
  return pattern.empty() ? band : remove_fixed_pattern(band,pattern);
}
std::vector<Proposal> coarse_proposals(const Image &reference, const Image &probe,
                                       const Image &ridge_pattern={}) {
  const Complex ref_ridge = spectrum(prepared_ridge(reference,ridge_pattern));
  const Image probe_ridge = prepared_ridge(probe,ridge_pattern);
  const Image ones = Image::ones(side, side);
  const Complex ones_fft = spectrum(ones);
  std::vector<Proposal> proposals;
  for (int angle = -30; angle <= 30; angle += 3) {
    const Image mask = rotate(ones, angle, cv::INTER_NEAREST);
    const Image overlap = correlate(ones_fft, spectrum(mask));
    const Image response = correlate(ref_ridge, spectrum(rotate(probe_ridge, angle, cv::INTER_LINEAR).mul(mask)));
    Proposal best{-1e9f, angle, 0, 0};
    for (int y = 0; y < fft_side; ++y) {
      for (int x = 0; x < fft_side; ++x) {
        if (std::min(x, fft_side-x) > 48 || std::min(y, fft_side-y) > 48) continue;
        const float ov = overlap(y,x);
        const float r = ov >= min_overlap ? response(y,x) / std::max(ov,1.f) : -1.f;
        const float evidence = r * std::sqrt(std::max(ov,0.f));
        if (evidence > best.evidence) best = {evidence,angle,x,y};
      }
    }
    proposals.push_back(best);
  }
  std::sort(proposals.begin(),proposals.end(),[](const auto &a,const auto &b){return a.evidence>b.evidence;});
  return proposals;
}

std::vector<Candidate> detail_candidates(const Image &reference, const Image &probe,
                                         const std::vector<Proposal> &proposals,
                                         const Image &detail_pattern={}) {
  const Complex ref_detail = spectrum(prepared_detail(reference,detail_pattern));
  const Image probe_detail = prepared_detail(probe,detail_pattern);
  const Image ones = Image::ones(side, side);
  const Complex ones_fft = spectrum(ones);
  std::vector<Candidate> candidates;
  for (const auto &proposal: proposals) {
    for (int angle=proposal.angle-2;angle<=proposal.angle+2;++angle) {
      const Image mask = rotate(ones, angle, cv::INTER_NEAREST);
      const Image overlap = correlate(ones_fft, spectrum(mask));
      const Image response = correlate(ref_detail, spectrum(rotate(probe_detail, angle, cv::INTER_LINEAR).mul(mask)));
      Candidate best{-1e9f,0,0,angle,0,0};
      for (int dy=-2;dy<=2;++dy) for(int dx=-2;dx<=2;++dx) {
        const int y=(proposal.y+dy+fft_side)%fft_side, x=(proposal.x+dx+fft_side)%fft_side;
        const float ov=overlap(y,x);
        const float r=ov>=min_overlap ? response(y,x)/std::max(ov,1.f) : -1.f;
        const float z=r*std::sqrt(std::max(ov,1.f)/effective_pixels);
        if(z>best.z)best={z,r,ov/(side*side),angle,x,y};
      }
      candidates.push_back(best);
    }
  }
  std::sort(candidates.begin(),candidates.end(),[](const auto &a,const auto &b){return a.z>b.z;});
  return candidates;
}

std::vector<Candidate> match_integer(const Image &reference, const Image &probe,
                                     const Image &ridge_pattern={}, const Image &detail_pattern={}) {
  return detail_candidates(reference,probe,coarse_proposals(reference,probe,ridge_pattern),detail_pattern);
}

struct Refined { float z, r, overlap, dx, dy; int angle; };

Complex shift(const Complex &source) {
  Complex result(source.rows,source.cols);
  const int n=source.rows;
  for(int y=0;y<n;++y)for(int x=0;x<n;++x)
    result((y+n/2)%n,(x+n/2)%n)=source(y,x);
  return result;
}

Refined refine(const Image &reference, const Image &probe, const std::vector<Candidate> &candidates,
               const Image &detail_pattern={}) {
  const Complex ref_fft=spectrum(prepared_detail(reference,detail_pattern));
  const Image probe_detail=prepared_detail(probe,detail_pattern);
  Refined best{-1e9f,0,0,0,0,0};
  const int n=fft_side, up=4, big=n*up;
  for(size_t index=0;index<std::min<size_t>(8,candidates.size());++index) {
    const auto &c=candidates[index];
    const Image mask=rotate(Image::ones(side,side),c.angle,cv::INTER_NEAREST);
    const Complex probe_fft=spectrum(rotate(probe_detail,c.angle,cv::INTER_LINEAR).mul(mask));
    Complex product;
    cv::mulSpectrums(ref_fft,probe_fft,product,0,true);
    const Complex centered=shift(product);
    Complex padded=Complex::zeros(big,big);
    centered.copyTo(padded(cv::Rect((big-n)/2,(big-n)/2,n,n)));
    Complex unshifted=shift(padded);
    Image response;
    cv::dft(unshifted,response,cv::DFT_INVERSE|cv::DFT_REAL_OUTPUT|cv::DFT_SCALE);
    float peak=-1e9f, px=0, py=0;
    for(int oy=-up;oy<=up;++oy)for(int ox=-up;ox<=up;++ox) {
      const float value=response((c.y*up+oy+big)%big,(c.x*up+ox+big)%big)*up*up;
      if(value>peak){peak=value;px=float(ox)/up;py=float(oy)/up;}
    }
    const float pixels=std::max(1.f,c.overlap*side*side);
    const float r=peak/pixels;
    const float z=r*std::sqrt(pixels/effective_pixels);
    if(z>best.z)best={z,r,c.overlap,
        float(c.x<=48?c.x:c.x-n)+px,float(c.y<=48?c.y:c.y-n)+py,c.angle};
  }
  return best;
}
}

#ifndef ELAN_TOUCH_NO_MATCH_STANDALONE
int main() {
  elan_touch::Image reference(80,80), probe(80,80);
  if(std::fread(reference.ptr<float>(),sizeof(float),reference.total(),stdin)!=reference.total())return 2;
  if(std::fread(probe.ptr<float>(),sizeof(float),probe.total(),stdin)!=probe.total())return 2;
  elan_touch::Image ridge_pattern, detail_pattern;
  elan_touch::Image optional(80,80);
  const auto count=std::fread(optional.ptr<float>(),sizeof(float),optional.total(),stdin);
  if(count) {
    if(count!=optional.total())return 2;
    ridge_pattern=optional.clone();
    if(std::fread(optional.ptr<float>(),sizeof(float),optional.total(),stdin)!=optional.total())return 2;
    detail_pattern=optional.clone();
  }
  auto results=elan_touch::match_integer(reference,probe,ridge_pattern,detail_pattern);
  if(results.empty())return 3;
  const auto &best=results[0];
  const auto fine=elan_touch::refine(reference,probe,results,detail_pattern);
  std::printf("%.8f %.8f %.8f %d %d %d %.8f %.8f %.8f %d %.3f %.3f\n",
    best.z,best.r,best.overlap,best.angle,best.x,best.y,
    fine.z,fine.r,fine.overlap,fine.angle,fine.dx,fine.dy);
  return 0;
}

#endif
