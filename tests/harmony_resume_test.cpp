#include <cstdio>
#include "KMHarmony.h"
using namespace km;
struct StubCV : ContentModel { bool run(const float*, int n, std::vector<float>& f, int& t) override { t = n/320 + 1; f.assign((size_t)t*768, 0.f); return true; } };
struct StubVoice : VoiceModel { bool run(const float*, int T, const int64_t*, const float* f0, const float* rnd, std::vector<float>& a) override {
    a.resize((size_t)T*480); for(int i=0;i<T*480;++i){ a[i]= f0[i/480]>0 ? 0.2f*rnd[(i/480)] : 0; } return true; } };   // Ausgabe hängt vom Rauschen pro Bild ab
int main(){ double fs=48000; long long n=(long long)(12*fs); std::vector<float> x(n); for(long long i=0;i<n;++i) x[i]=(float)(0.3*std::sin(2*kPi*220*i/fs));
  auto mk=[&](){ OfflineHarmonyJob j; j.content=std::make_shared<StubCV>(); j.voices[0]=std::make_shared<StubVoice>(); j.params.mode=harmony::modeLead; j.params.slot[0].on=true; j.params.feeling=0.5f; return j; };
  std::vector<float> full(n,0), part(n,0); const float* in[1]={x.data()};
  { auto j=mk(); j.out[0]=full.data(); j.run(in,1,n,fs); }
  { auto j=mk(); j.out[0]=part.data(); std::atomic<bool> c{false}; j.cancel=&c; j.progress=[&](long long v){ if(v>(long long)(5*fs)) c=true; }; j.run(in,1,n,fs); }
  long long resumeAt=(long long)(4.5*fs);
  { auto j=mk(); j.out[0]=part.data(); j.writeFrom[0]=resumeAt; j.run(in,1,n,fs); }
  double maxd=0; for(long long i=resumeAt+(long long)(0.06*fs);i<n-1000;++i) maxd=std::max(maxd,(double)std::abs(full[i]-part[i]));
  double maxd0=0; for(long long i=1000;i<resumeAt;++i) maxd0=std::max(maxd0,(double)std::abs(full[i]-part[i]));
  printf("Fortsetzen: Unterschied zur Komplett-Berechnung vor %.6f, nach dem Fortsetzpunkt %.6f\n", maxd0, maxd); }
