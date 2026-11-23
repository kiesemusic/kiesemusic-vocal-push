#include "KMHarmonicFx.h"
#include <cstdio>
#include <chrono>
#include <string>
using namespace km;
std::vector<float> load(const char*f){FILE*fp=fopen(f,"rb");std::vector<float> d;float b[4096];size_t n;while((n=fread(b,4,4096,fp))>0)d.insert(d.end(),b,b+n);fclose(fp);return d;}
int main(int argc,char**argv){
  auto x=load("/home/claude/snip/Main_Vocal_DRY_als_Vorlage.raw"); const double fs=48000; size_t N=(size_t)(24*fs);
  struct V{std::string name; hfx::DelayParams d; hfx::ReverbParams r;};
  std::vector<V> vs;
  { V v; v.name="D_fest"; v.d.on=true; vs.push_back(v);} 
  { V v; v.name="D_random2"; v.d.on=true; v.d.mode=1; v.d.octaves=2; vs.push_back(v);} 
  { V v; v.name="D_orbit"; v.d.on=true; v.d.orbit=true; vs.push_back(v);} 
  { V v; v.name="R_smooth"; v.r.on=true; v.r.mix=0.5f; vs.push_back(v);} 
  { V v; v.name="R_epic_floating"; v.r.on=true; v.r.mix=0.5f; v.r.character=1; v.r.glide=1.2f; vs.push_back(v);} 
  { V v; v.name="R_terz"; v.r.on=true; v.r.mix=0.5f; v.r.voicing=1; vs.push_back(v);} 
  for(auto& v: vs){
    hfx::HarmonicFx h; h.prepare(fs);
    hfx::Context c; c.playing=true; c.bpm=60.0/(2.925/4); c.keyTonic=4; c.keyMinor=true;
    const int CH[4]={4*2+1,0,7*2,2*2};
    std::vector<float> out(2*(N+4*48000));
    auto t0=std::chrono::steady_clock::now();
    for(size_t i=0;i<N+4*48000;i+=512){
      c.t0=i/fs; c.nseg=0;
      for(int k=-2;k<12 && c.nseg<32;++k){ int idx=(int)std::floor((c.t0+0.3)/2.925)+k; if(idx<0) continue; hfx::Seg s; s.s=idx*2.925-0.3; s.e=s.s+2.925; s.chord=CH[idx%4]; c.segs[c.nseg++]=s; }
      h.setBlock(c,v.d,v.r);
      for(size_t j=i;j<std::min(i+512,N+4*48000);++j){ double l=0,r=0; double in=j<N?x[j]:0; h.process(in,0,l,r); out[2*j]=(float)(in+l); out[2*j+1]=(float)(in+r); }
    }
    double sec=std::chrono::duration<double>(std::chrono::steady_clock::now()-t0).count();
    bool ok=true; double pk=0; for(float f:out){ if(!std::isfinite(f)) ok=false; pk=std::max(pk,(double)std::abs(f)); }
    printf("%-16s %.2fs Rechenzeit fuer 28s Audio (%.0f%% Echtzeit)  ok=%d peak=%.2f\n",v.name.c_str(),sec,100*sec/28,ok,pk);
    FILE*f=fopen((v.name+".raw").c_str(),"wb"); fwrite(out.data(),4,out.size(),f); fclose(f);
  }
}
