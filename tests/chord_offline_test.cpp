// Test: Chord Detector (offline) -> Akkorde pro 10 ms -> Harmonien offline (wie über ARA)
// Aufruf: chord_offline_test <chords_mono_f32_48k.raw>   (ohne Datei: synthetische Akkorde Em C G D)
#include <cstdio>
#include "KMHarmony.h"
using namespace km;
struct StubCV : ContentModel { bool run(const float*, int n, std::vector<float>& f, int& t) override { t = n/320 + 1; f.assign((size_t)t*768, 0.f); return true; } };
struct StubVoice : VoiceModel { bool run(const float*, int T, const int64_t*, const float* f0, const float*, std::vector<float>& a) override {
    a.resize((size_t)T*480); double p=0; for(int i=0;i<T*480;++i){ double f=f0[i/480]; p+= f/48000.0; a[i]= f>0? 0.2*std::sin(2*kPi*p):0; } return true; } };
static const double fs=48000;
int domNote(const std::vector<float>& x, double t0, double len=0.12){ size_t a=(size_t)(t0*fs), n=(size_t)(len*fs); if(a+n>=x.size()) return -1; double best=0; int bn=-1;
  for(int m=40;m<84;++m){ double f=harmony::midiToHz(m), re=0,im=0; for(size_t i=0;i<n;++i){ double w=0.5-0.5*std::cos(2*kPi*i/n); re+=x[a+i]*w*std::cos(2*kPi*f*i/fs); im+=x[a+i]*w*std::sin(2*kPi*f*i/fs);} double v=std::hypot(re,im); if(v>best){best=v;bn=m;} }
  return best>3? bn:-1; }
int main(int argc,char**argv){
  std::vector<float> sc;
  if(argc>1){ FILE*f=fopen(argv[1],"rb"); float b[4096]; size_t n; while((n=fread(b,4,4096,f))>0) sc.insert(sc.end(),b,b+n); fclose(f); }
  else { const int ch[4][3]={{52,55,59},{48,52,55},{43,47,50},{50,54,57}}; sc.resize((size_t)(23.4*fs));
    for(size_t i=0;i<sc.size();++i){ double t=i/fs; const int* c=ch[((int)(t/2.925))%4]; double v=0; for(int k=0;k<3;++k) for(int h=1;h<5;++h) v+=0.06/h*std::sin(2*kPi*harmony::midiToHz(c[k])*h*t); sc[i]=(float)v; } }
  const long long n=(long long)sc.size(); const int hop=480;
  auto chordsV = chords::detectOffline(sc.data(), n, fs, hop);
  const char* truth[4]={"Em","C","G","D"}; const int truthCode[4]={4*2+1,0,7*2,2*2};
  int ok=0,tot=0;
  for(size_t f=0; f<chordsV.size(); ++f){ double t=f*0.01; double ph=std::fmod(t,2.925); if(ph<0.15||ph>2.85) continue; ++tot; if(chordsV[f]==truthCode[((int)(t/2.925))%4]) ++ok; }
  printf("Akkord-Erkennung offline: %d von %d Bildern richtig (%.1f %%)\n", ok, tot, 100.0*ok/std::max(1,tot));
  // Harmonien offline mit diesen Akkorden (Lead singt E4)
  std::vector<float> lead((size_t)n); for(long long i=0;i<n;++i) lead[(size_t)i]=(float)(0.3*std::sin(2*kPi*329.63*i/fs));
  OfflineHarmonyJob job; job.content=std::make_shared<StubCV>(); job.voices[0]=std::make_shared<StubVoice>(); job.voices[1]=std::make_shared<StubVoice>();
  job.params.mode=harmony::modeBeat; job.params.feeling=1.0f;
  job.params.slot[0].on=true; job.params.slot[0].interval=harmony::ivThirdUp; job.params.slot[1].on=true; job.params.slot[1].interval=harmony::ivFifthDown;
  std::vector<float> o0((size_t)n), o1((size_t)n); job.out[0]=o0.data(); job.out[1]=o1.data(); job.chords=chordsV;
  const float* in[1]={lead.data()}; job.run(in,1,n,fs);
  const int exp0[4]={67,67,67,66}, exp1[4]={55,55,55,57}; int hok=0,htot=0;
  for(double t=0.5;t<23.0;t+=0.1){ double ph=std::fmod(t,2.925); if(ph<0.2||ph>2.75) continue; int ci=((int)(t/2.925))%4; int a=domNote(o0,t), b=domNote(o1,t); ++htot; if(a==exp0[ci]&&b==exp1[ci]) ++hok; }
  printf("Harmonien folgen den Akkorden (%s/%s/%s/%s): %d von %d Stellen richtig\n", truth[0],truth[1],truth[2],truth[3], hok, htot);
  const bool pass = ok > 0.95*tot && hok > 0.9*htot;
  printf(pass? "Alle Akkord-Tests bestanden\n" : "FEHLER\n");
  return pass?0:1;
}
