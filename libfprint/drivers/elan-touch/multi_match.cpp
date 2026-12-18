/* Offline multi-view harness for the native matcher, not a libfprint entry point. */
#define ELAN_TOUCH_NO_MATCH_STANDALONE
#include "integer_match.cpp"
#include <cstdint>
#include <vector>

namespace elan_touch {
struct MultiResult { Refined match; int view; };
struct IndexedCandidate { Candidate candidate; int view; };
struct IndexedProposal { Proposal proposal; int view; };

MultiResult match_views(const std::vector<Image> &views, const Image &probe,
                        const Image &ridge_pattern={}, const Image &detail_pattern={}) {
  std::vector<IndexedProposal> proposals;
  for (size_t i=0;i<views.size();++i) {
    for (const auto &proposal: coarse_proposals(views[i],probe,ridge_pattern))
      proposals.push_back({proposal,static_cast<int>(i)});
  }
  std::sort(proposals.begin(),proposals.end(),[](const auto &a,const auto &b){
    return a.proposal.evidence>b.proposal.evidence;
  });
  std::vector<std::vector<Proposal>> selected(views.size());
  for(size_t i=0;i<std::min<size_t>(60,proposals.size());++i) {
    const auto &entry=proposals[i];
    selected[entry.view].push_back(entry.proposal);
  }
  std::vector<IndexedCandidate> candidates;
  for(size_t i=0;i<views.size();++i) {
    if(selected[i].empty())continue;
    for(const auto &candidate: detail_candidates(views[i],probe,selected[i],detail_pattern))
      candidates.push_back({candidate,static_cast<int>(i)});
  }
  std::sort(candidates.begin(),candidates.end(),[](const auto &a,const auto &b){
    return a.candidate.z>b.candidate.z;
  });
  MultiResult best{{-1e9f,0,0,0,0,0},-1};
  for (size_t i=0;i<std::min<size_t>(8,candidates.size());++i) {
    const auto &entry=candidates[i];
    const auto result=refine(views[entry.view],probe,{entry.candidate},detail_pattern);
    if(result.z>best.match.z)best={result,entry.view};
  }
  return best;
}
}

#ifndef ELAN_TOUCH_NO_MULTI_STANDALONE
int main() {
  std::uint32_t count=0;
  if(std::fread(&count,sizeof(count),1,stdin)!=1 || count<1 || count>64)return 2;
  std::vector<elan_touch::Image> views;
  for(std::uint32_t i=0;i<count;++i){
    elan_touch::Image view(80,80);
    if(std::fread(view.ptr<float>(),sizeof(float),view.total(),stdin)!=view.total())return 2;
    views.push_back(view);
  }
  elan_touch::Image probe(80,80);
  if(std::fread(probe.ptr<float>(),sizeof(float),probe.total(),stdin)!=probe.total())return 2;
  elan_touch::Image ridge_pattern,detail_pattern,optional(80,80);
  const auto n=std::fread(optional.ptr<float>(),sizeof(float),optional.total(),stdin);
  if(n){
    if(n!=optional.total())return 2;
    ridge_pattern=optional.clone();
    if(std::fread(optional.ptr<float>(),sizeof(float),optional.total(),stdin)!=optional.total())return 2;
    detail_pattern=optional.clone();
  }
  const auto best=elan_touch::match_views(views,probe,ridge_pattern,detail_pattern);
  const auto &result=best.match;
  std::printf("%.8f %.8f %.8f %d %d %.3f %.3f\n",result.z,result.r,result.overlap,best.view,result.angle,result.dx,result.dy);
  return 0;
}
#endif
