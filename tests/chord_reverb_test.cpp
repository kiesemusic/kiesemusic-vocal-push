#include "KMHarmonicFx.h"
#include <cstdio>
#include <chrono>
#include <string>
using namespace km;
std::vector<float> load(const char*f){FILE*fp=fopen(f,"rb");std::vector<float> d;float b[4096];size_t n;while((n=fread(b,4,4096,fp))>0)d.insert(d.end(),b,b+n);fclose(fp);return d;}
int main(int argc,char**argv){
  auto x=load("/home/claude/snip/Main_Vocal_DRY_als_Vorlage.raw"); const double fs=48000; size_t N=(size_t)(24*fs), T=N+5*48000;
  struct V{std::string name; hfx::ReverbParams r;};
  std::vector<V> vs;
  auto base=[](){ hfx::ReverbParams r; r.on=true; r.mix=0.5f; r.size=0.6f; r.glide=0.6f; return r; };
  { V v{"A",base()}; v.r.algo=0; v.r.tailGlide=true; vs.push_back(v);}
  { V v{"B",base()}; v.r.algo=0; v.r.tailGlide=false; vs.push_back(v);}
  { V v{"C",base()}; v.r.algo=1; v.r.tailGlide=true; vs.push_back(v);}
  { V v{"D",base()}; v.r.algo=2; v.r.voicing=1; v.r.tailGlide=true; v.r.mix=0.55f; vs.push_back(v);}
  for(auto& v: vs){
    if(argc>1 && v.name!=argv[1]) continue;
    hfx::HarmonicFx h; h.prepare(fs); hfx::DelayParams d; d.on=false;
    hfx::Context c; c.playing=true; c.bpm=60.0/(2.925/4); c.keyTonic=4; c.keyMinor=true;
    const int CH[4]={4*2+1,0,7*2,2*2};
    std::vector<float> out(2*T), wet(2*T);
    auto t0=std::chrono::steady_clock::now();
    for(size_t i=0;i<T;i+=512){
      c.t0=i/fs; c.nseg=0;
      for(int k=-2;k<12 && c.nseg<32;++k){ int idx=(int)std::floor((c.t0+0.3)/2.925)+k; if(idx<0) continue; hfx::Seg s; s.s=idx*2.925-0.3; s.e=s.s+2.925; s.chord=CH[idx%4]; c.segs[c.nseg++]=s; }
      h.setBlock(c,d,v.r);
      for(size_t j=i;j<std::min(i+512,T);++j){ double l=0,r=0; double in=j<N?x[j]:0; h.process(in,0,l,r); out[2*j]=(float)(in+l); out[2*j+1]=(float)(in+r); wet[2*j]=l; wet[2*j+1]=r;}
    }
    double sec=std::chrono::duration<double>(std::chrono::steady_clock::now()-t0).count();
    bool ok=true; double pk=0,rms=0; for(float f:wet){ if(!std::isfinite(f)) ok=false; pk=std::max(pk,(double)std::abs(f)); rms+=f*f;}
    printf("%s %.0f%% Echtzeit ok=%d wetpeak=%.2f wetrms=%.4f\n",v.name.c_str(),100*sec/(T/fs),ok,pk,std::sqrt(rms/wet.size()));
    FILE*f=fopen(("V_"+v.name+".raw").c_str(),"wb"); fwrite(out.data(),4,out.size(),f); fclose(f);
    f=fopen(("W_"+v.name+".raw").c_str(),"wb"); fwrite(wet.data(),4,wet.size(),f); fclose(f);
  }
}
