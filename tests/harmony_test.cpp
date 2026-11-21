#include <cstdio>
#include "KMHarmony.h"
using namespace km;
struct StubCV : ContentModel { bool run(const float*, int n, std::vector<float>& f, int& t) override { t = n/320 + 1; f.assign((size_t)t*768, 0.f); return true; } };
struct StubVoice : VoiceModel {
  double ph=0;
  bool run(const float*, int T, const int64_t*, const float* f0, const float*, std::vector<float>& a) override {
    a.resize((size_t)T*480); double p=0;
    for(int i=0;i<T*480;++i){ double f=f0[i/480]; p+= f/48000.0; a[i]= f>0? 0.2*std::sin(2*kPi*p):0; } return true; } };
double dft(const std::vector<float>& x, size_t a, size_t n, double f, double fs){ double re=0,im=0; for(size_t i=0;i<n;++i){ double w=0.5-0.5*std::cos(2*kPi*i/n); re+=x[a+i]*w*std::cos(2*kPi*f*i/fs); im+=x[a+i]*w*std::sin(2*kPi*f*i/fs);} return std::hypot(re,im); }
int main(){
  double fs=44100; HarmonyEngine e; e.loadContent=[]{return std::make_shared<StubCV>();}; e.loadVoice=[](int){return std::make_shared<StubVoice>();};
  e.prepare(fs,512);
  HarmonyEngine::Params p; p.enabled=true; p.pitchHum=0; p.timeHum=0; p.slot[0].on=true; p.slot[0].octave=1; p.slot[0].pan=0; p.female[0]=true;
  p.slot[1].on=true; p.slot[1].octave=-1; p.slot[1].pan=0;
  e.setParams(p);
  const int N=(int)(8*fs), B=512; std::vector<float> L(N),R(N),HL(N),HR(N),sc(B,0.f);
  for(int i=0;i<N;++i){ double t=i/fs; double env = (std::fmod(t,2.0)<1.6)?1:0; L[i]=R[i]=(float)(0.3*env*std::sin(2*kPi*220*t)); }
  e.setNonRealtime(true);
  for(int i=0;i<N;i+=B){ int n=std::min(B,N-i); e.process(&L[i],&R[i],2,n,nullptr,nullptr,&HL[i],&HR[i]); }
  int lat=e.latencySamples(); printf("latency %.3f s, mode %d, cpu %.3f\n", lat/fs, e.status.mode.load(), e.status.cpu.load());
  std::vector<float> H(N); for(int i=0;i<N;++i) H[i]=HL[i]+HR[i];
  size_t a=(size_t)(4.6*fs);
  printf("harm 440: %.1f  110: %.1f  220: %.1f\n", dft(H,a,8192,440,fs), dft(H,a,8192,110,fs), dft(H,a,8192,220,fs));
  // Ausrichtung: Einsatz der Lead (verzögert) vs. Harmonie
  auto onset=[&](const std::vector<float>& x, double from){ for(size_t i=(size_t)(from*fs);i<(size_t)N;++i) if(std::abs(x[i])>0.05) return i/fs; return -1.0; };
  printf("Einsatz Lead %.3f s, Harmonie %.3f s\n", onset(L,4.0), onset(H,4.0));
  // MIDI-Test
  HarmonyEngine m; m.loadContent=e.loadContent; m.loadVoice=e.loadVoice; m.prepare(fs,512);
  HarmonyEngine::Params q=p; q.slot[0].octave=0; q.slot[1].octave=0; m.setParams(q); m.setNonRealtime(true);
  std::vector<float> L2(N),R2(N),H2L(N),H2R(N);
  for(int i=0;i<N;++i){ double t=i/fs; L2[i]=R2[i]=(float)(0.3*std::sin(2*kPi*220*t)); }
  m.midiNote(60,true); m.midiNote(64,true); m.midiNote(67,true);
  for(int i=0;i<N;i+=B){ int n=std::min(B,N-i); m.process(&L2[i],&R2[i],2,n,nullptr,nullptr,&H2L[i],&H2R[i]); }
  std::vector<float> H2(N); for(int i=0;i<N;++i) H2[i]=H2L[i]+H2R[i];
  printf("MIDI C-E-G, 2 Stimmen: C4 %.1f  E4 %.1f  G4 %.1f  (mode %d, Noten %d/%d)\n", dft(H2,a,8192,261.63,fs), dft(H2,a,8192,329.63,fs), dft(H2,a,8192,392.0,fs), m.status.mode.load(), m.status.note[0].load(), m.status.note[1].load());
}
