#include <cstdio>
#include <map>
#include "KMHarmony.h"
using namespace km;
struct StubCV : ContentModel { bool run(const float*, int n, std::vector<float>& f, int& t) override { t = n/320 + 1; f.assign((size_t)t*768, 0.f); return true; } };
struct StubVoice : VoiceModel { bool run(const float*, int T, const int64_t*, const float* f0, const float*, std::vector<float>& a) override {
    a.resize((size_t)T*480); double p=0; for(int i=0;i<T*480;++i){ double f=f0[i/480]; p+= f/48000.0; a[i]= f>0? 0.2*std::sin(2*kPi*p):0; } return true; } };
static double fs=44100;
// dominante Tonhöhe (MIDI) in einem Fenster per DFT-Suche über Halbtöne
int domNote(const std::vector<float>& x, double t0, double len=0.3){ size_t a=(size_t)(t0*fs), n=(size_t)(len*fs); double best=0; int bn=-1;
  for(int m=36;m<96;++m){ double f=harmony::midiToHz(m), re=0,im=0; for(size_t i=0;i<n;++i){ double w=0.5-0.5*std::cos(2*kPi*i/n); re+=x[a+i]*w*std::cos(2*kPi*f*i/fs); im+=x[a+i]*w*std::sin(2*kPi*f*i/fs);} double v=std::hypot(re,im); if(v>best){best=v;bn=m;} }
  return best>5? bn:-1; }
const char* nn(int m){ static char bb[8][8]; static int bi=0; char* b=bb[bi++%8]; static const char* N[12]={"C","C#","D","D#","E","F","F#","G","G#","A","A#","B"}; if(m<0) return "--"; snprintf(b,8,"%s%d",N[m%12],m/12-1); return b; }
struct Run { std::vector<float> L,R,HL,HR; HarmonyEngine e; };
void run(Run& r, HarmonyEngine::Params p, int N, std::function<float(int)> lead, std::function<float(int)> sc, std::function<void(HarmonyEngine&,int)> midi){
  r.e.loadContent=[]{return std::make_shared<StubCV>();}; r.e.loadVoice=[](int){return std::make_shared<StubVoice>();};
  r.e.prepare(fs,512); r.e.setParams(p); r.e.setNonRealtime(true);
  r.L.resize(N); r.R.resize(N); r.HL.resize(N); r.HR.resize(N); std::vector<float> S(N);
  for(int i=0;i<N;++i){ r.L[i]=r.R[i]=lead(i); S[i]=sc?sc(i):0; }
  for(int i=0;i<N;i+=512){ int n=std::min(512,N-i); if(midi) midi(r.e,i); r.e.process(&r.L[i],&r.R[i],2,n,sc?&S[i]:nullptr,nullptr,&r.HL[i],&r.HR[i]); }
}
int main(){
  int fails=0;
  // ---------- BEAT: C-Dur-Kadenz im Sidechain, Lead singt E4 / A4 / D5 -> Terz drüber diatonisch G4 / C5 / F5
  { Run r; HarmonyEngine::Params p; p.enabled=true; p.mode=harmony::modeBeat; p.feeling=0; p.humanize=0;
    p.slot[0].on=true; p.slot[0].interval=harmony::ivThirdUp; p.slot[0].pan=-1;
    p.slot[1].on=true; p.slot[1].interval=harmony::ivFifthDown; p.slot[1].pan=1;
    const int N=(int)(20*fs);
    auto chordAt=[](double t){ static const int ch[4][3]={{48,52,55},{45,48,52},{41,45,48},{43,47,50}}; return ch[((int)(t/2))%4]; };
    auto sc=[&](int i)->float{ double t=i/fs; const int* c=chordAt(t); double v=0; for(int k=0;k<3;++k) for(int h=1;h<6;++h) v+=0.08/h*std::sin(2*kPi*harmony::midiToHz(c[k]+12)*h*t); v+=0.15*std::sin(2*kPi*harmony::midiToHz(c[0]-12)*t); return (float)v; };
    auto lead=[&](int i)->float{ double t=i/fs; int seg=((int)t)%3; int m= seg==0?64:(seg==1?69:74); double env=std::fmod(t,1.0)<0.85; return (float)(0.3*env*std::sin(2*kPi*harmony::midiToHz(m)*t)); };
    run(r,p,N,lead,sc,nullptr);
    double lat=r.e.latencySamples()/fs;
    printf("BEAT: Tonart %s %s (bekannt %d), Akkord-Anzeige %d, Modus %d, SC %.1f dB\n", nn(60+r.e.status.keyTonic.load()), r.e.status.keyMinor?"Moll":"Dur", (int)r.e.status.keyKnown.load(), r.e.status.chordRoot.load(), r.e.status.mode.load(), r.e.status.scDb.load());
    for(double t: {12.3, 13.3, 14.3, 15.3, 16.3, 17.3}){ int ln=domNote(r.L,t+lat), h0=domNote(r.HL,t+lat), h1=domNote(r.HR,t+lat);
      // Harmonien bleiben im gerade gespielten Akkord (F, F, G, G, C, C)
      static const std::map<int,std::pair<int,int>> ex={{123,{65,57}},{133,{72,60}},{143,{79,67}},{153,{67,55}},{163,{72,60}},{173,{76,67}}};
      const auto e2=ex.at((int)std::lround(t*10)); int exp0=e2.first, exp1=e2.second;
      bool ok = h0==exp0 && h1==exp1; if(!ok) fails++;
      printf("  t=%.1f Lead %s -> Terz+ %s (soll %s), Quinte- %s (soll %s) %s\n", t, nn(ln), nn(h0), nn(exp0), nn(h1), nn(exp1), ok?"OK":"FEHLER"); }
  }
  // ---------- BEAT in a-Moll: Lead C5 -> Terz+ = E5, Lead B4 -> D5
  { Run r; HarmonyEngine::Params p; p.enabled=true; p.mode=harmony::modeBeat; p.feeling=0; p.humanize=0; p.slot[0].on=true; p.slot[0].interval=harmony::ivThirdUp; p.slot[0].pan=-1;
    const int N=(int)(20*fs);
    auto sc=[&](int i)->float{ double t=i/fs; static const int ch[4][3]={{45,48,52},{41,45,48},{43,47,50},{40,44,47}}; const int* c=ch[((int)(t/2))%4]; double v=0; for(int k=0;k<3;++k) for(int h=1;h<6;++h) v+=0.08/h*std::sin(2*kPi*harmony::midiToHz(c[k]+12)*h*t); v+=0.2*std::sin(2*kPi*harmony::midiToHz(c[0]-12)*t); return (float)v; };
    auto lead=[&](int i)->float{ double t=i/fs; int m= ((int)t)%2==0?72:71; return (float)(0.3*(std::fmod(t,1.0)<0.85)*std::sin(2*kPi*harmony::midiToHz(m)*t)); };
    run(r,p,N,lead,sc,nullptr); double lat=r.e.latencySamples()/fs;
    printf("BEAT Moll: Tonart %s %s\n", nn(60+r.e.status.keyTonic.load()), r.e.status.keyMinor?"Moll":"Dur");
    for(double t: {14.3,15.3}){ int ln=domNote(r.L,t+lat), h=domNote(r.HL,t+lat); int exp= 76;   /* E-Dur-Akkord: C5 -> E5, H4 -> E5 (Akkordton) */ bool ok=h==exp; if(!ok) fails++; printf("  Lead %s -> %s (soll %s) %s\n", nn(ln), nn(h), nn(exp), ok?"OK":"FEHLER"); }
  }
  // ---------- MIDI: C3 E3 G3 B3 gehalten; Stimme 1 = Note 1, Stimme 2 = Note 3 (+1 Okt), Stimme 10 = Note 4; dann Akkordwechsel
  { Run r; HarmonyEngine::Params p; p.enabled=true; p.mode=harmony::modeMidi; p.feeling=0; p.humanize=0;
    p.slot[0].on=true; p.slot[0].midiNote=1; p.slot[0].pan=-1;
    p.slot[1].on=true; p.slot[1].midiNote=3; p.slot[1].octave=1; p.slot[1].pan=1;
    const int N=(int)(12*fs);
    auto lead=[&](int i)->float{ double t=i/fs; return (float)(0.3*std::sin(2*kPi*220*t)); };
    run(r,p,N,lead,nullptr,[&](HarmonyEngine& e,int i){ double t=i/fs;
        static int st=-1; int want = t<5?0:1; if(want!=st){ e.allNotesOff(); if(want==0){ for(int n: {48,52,55,59}) e.midiNote(n,true);} else { for(int n: {45,48,52}) e.midiNote(n,true);} st=want; } });
    double lat=r.e.latencySamples()/fs;
    printf("MIDI: Modus %d, gehaltene Noten %d, Akkord-Anzeige %d\n", r.e.status.mode.load(), r.e.status.midiHeld.load(), r.e.status.chordRoot.load());
    struct C{double t;int e0,e1;} cs[]={{2.0,48,67},{4.0,48,67},{6.5,45,64},{8.0,45,64}};
    for(auto c: cs){ int h0=domNote(r.HL,c.t+lat), h1=domNote(r.HR,c.t+lat); bool ok=h0==c.e0&&h1==c.e1; if(!ok) fails++; printf("  t=%.1f Stimme1 %s (soll %s), Stimme2 %s (soll %s) %s\n", c.t, nn(h0), nn(c.e0), nn(h1), nn(c.e1), ok?"OK":"FEHLER"); }
  }
  // ---------- MIDI: Stimme fordert Note 4, aber nur 3 Noten -> stumm; AUTO-Verteilung
  { Run r; HarmonyEngine::Params p; p.enabled=true; p.mode=harmony::modeMidi; p.feeling=0; p.humanize=0;
    p.slot[0].on=true; p.slot[0].midiNote=4; p.slot[0].pan=-1; p.female[0]=true;
    p.slot[9].on=true; p.slot[9].midiNote=0; p.slot[9].pan=1;
    const int N=(int)(6*fs);
    run(r,p,N,[&](int i)->float{ return (float)(0.3*std::sin(2*kPi*220*i/fs)); },nullptr,[&](HarmonyEngine& e,int i){ if(i==0){ for(int n: {45,48,52}) e.midiNote(n,true);} });
    double lat=r.e.latencySamples()/fs; int h0=domNote(r.HL,3+lat), h1=domNote(r.HR,3+lat);
    bool ok = h0<0 && h1==52; if(!ok) fails++;
    printf("MIDI Note 4 bei 3 Noten: Stimme1 %s (soll stumm), AUTO-Stimme %s (soll E3) %s\n", nn(h0), nn(h1), ok?"OK":"FEHLER");
  }
  // ---------- OKTAVE
  { Run r; HarmonyEngine::Params p; p.enabled=true; p.mode=harmony::modeLead; p.feeling=0; p.humanize=0; p.slot[0].on=true; p.slot[0].octave=-1; p.slot[0].pan=-1;
    const int N=(int)(6*fs);
    run(r,p,N,[&](int i)->float{ return (float)(0.3*std::sin(2*kPi*harmony::midiToHz(67)*i/fs)); },nullptr,nullptr);
    double lat=r.e.latencySamples()/fs; int h=domNote(r.HL,3+lat); bool ok=h==55; if(!ok) fails++; printf("OKTAVE -1: Lead G4 -> %s (soll G3) %s\n", nn(h), ok?"OK":"FEHLER"); }
  // ---------- TONART selbst gewählt: D-Dur, Lead F#4 -> Terz+ A4, Lead B4 -> D5; h-Moll identische Leiter, Lead D5 -> Quinte- G4
  { Run r; HarmonyEngine::Params p; p.enabled=true; p.mode=harmony::modeKey; p.keyTonic=2; p.keyMinor=false; p.feeling=0; p.humanize=0;
    p.slot[0].on=true; p.slot[0].interval=harmony::ivThirdUp; p.slot[0].pan=-1;
    p.slot[1].on=true; p.slot[1].interval=harmony::ivFifthDown; p.slot[1].pan=1;
    const int N=(int)(8*fs);
    run(r,p,N,[&](int i)->float{ double t=i/fs; int m= ((int)t)%2==0?66:71; return (float)(0.3*(std::fmod(t,1.0)<0.85)*std::sin(2*kPi*harmony::midiToHz(m)*t)); },nullptr,nullptr);
    double lat=r.e.latencySamples()/fs;
    for(double t: {4.3,5.3}){ int ln=domNote(r.L,t+lat), h0=domNote(r.HL,t+lat), h1=domNote(r.HR,t+lat); int e0= ln==66?69:74, e1= ln==66?59:64; bool ok=h0==e0&&h1==e1; if(!ok) fails++;
      printf("TONART D-Dur: Lead %s -> Terz+ %s (soll %s), Quinte- %s (soll %s) %s\n", nn(ln), nn(h0), nn(e0), nn(h1), nn(e1), ok?"OK":"FEHLER"); }
  }
  // ---------- TONART e-Moll mit gesperrtem Ton: Stimme 1 darf kein G singen (Lead E -> Terz wäre G -> nächster erlaubter Ton F#),
  //            Stimme 2 ohne Sperre singt G
  { Run r; HarmonyEngine::Params p; p.enabled=true; p.mode=harmony::modeKey; p.keyTonic=4; p.keyMinor=true; p.feeling=0; p.humanize=0;
    const int em = (1<<4)|(1<<6)|(1<<7)|(1<<9)|(1<<11)|(1<<0)|(1<<2);
    p.slot[0].on=true; p.slot[0].interval=harmony::ivThirdUp; p.slot[0].pan=-1; p.slot[0].noteMask = em & ~(1<<7);
    p.slot[1].on=true; p.slot[1].interval=harmony::ivThirdUp; p.slot[1].pan=1; p.slot[1].noteMask = em;
    const int N=(int)(8*fs);
    run(r,p,N,[&](int i)->float{ return (float)(0.3*std::sin(2*kPi*harmony::midiToHz(64)*i/fs)); },nullptr,nullptr);
    double lat=r.e.latencySamples()/fs; int h0=domNote(r.HL,4+lat), h1=domNote(r.HR,4+lat); bool ok=h0==66&&h1==67; if(!ok) fails++;
    printf("TON GESPERRT: Lead E4, Stimme1 ohne G -> %s (soll F#4), Stimme2 -> %s (soll G4) %s\n", nn(h0), nn(h1), ok?"OK":"FEHLER"); }
  // ---------- FEELING: Tonwechsel E4 -> G4 -> A4 (e-Moll, Terz +) – wie hart springt die Harmonie?
  for (float fe : {0.0f, 0.5f, 1.0f})
  { struct Rec : VoiceModel { std::vector<float>* log; bool run(const float*, int T, const int64_t*, const float* f0, const float*, std::vector<float>& a) override { for(int i=16;i<16+60;++i) log->push_back(f0[i]); a.assign((size_t)T*480,0.f); return true; } };
    auto log = std::make_shared<std::vector<float>>();
    HarmonyEngine e; e.loadContent=[]{return std::make_shared<StubCV>();}; e.loadVoice=[log](int){ auto v=std::make_shared<Rec>(); v->log=log.get(); return v; };
    e.prepare(fs,512); HarmonyEngine::Params p; p.enabled=true; p.mode=harmony::modeKey; p.keyTonic=4; p.keyMinor=true; p.feeling=fe; p.humanize=0;
    p.slot[0].on=true; p.slot[0].interval=harmony::ivThirdUp; e.setParams(p); e.setNonRealtime(true);
    const int N=(int)(12*fs); std::vector<float> L(N),R(N),HL(N),HR(N);
    double ph=0; auto noteAt=[](double t){ int seg=((int)(t/0.8))%3; return seg==0?64.0:(seg==1?67.0:69.0); };
    for(int i=0;i<N;++i){ double t=i/fs; double tt=std::fmod(t,0.8); double m=noteAt(t); if(tt<0.06) m=noteAt(t-0.1)+(m-noteAt(t-0.1))*(tt/0.06); ph+=harmony::midiToHz(m)/fs; L[i]=R[i]=(float)(0.3*std::sin(2*kPi*ph)); }
    for(int i=0;i<N;i+=512){ int n=std::min(512,N-i); e.process(&L[i],&R[i],2,n,nullptr,nullptr,&HL[i],&HR[i]); }
    double mx=0; int hard=0; for(size_t i=200;i+1<log->size();++i){ float a=(*log)[i], b=(*log)[i+1]; if(a>0&&b>0){ double d=std::abs(12*std::log2(b/a)); mx=std::max(mx,d); if(d>0.5) hard++; } }
    printf("FEELING %3.0f %%: größter Schritt der Harmonie pro 10 ms %.2f Halbtöne, harte Schritte (>0,5 HT) %d\n", fe*100, mx, hard);
    static double mx0=0; static int hard0=0; if (fe==0.0f) { mx0=mx; hard0=hard; }
    if (fe==0.5f && !(mx < mx0 && hard < hard0)) fails++;            // mit FEELING weicher
  }
  // ---------- HUMANIZE: Versatz pro Stimme (nachträglich) – 0 = exakt; 100 % = schief + unrhythmisch, jede Stimme anders
  for (float a : {0.0f, 0.5f, 1.0f})
  { double fs2=48000; double maxC=0, sumC=0; long cnt=0; double maxOff=0; std::vector<double> tOffs[3];
    for (int v=0; v<3; ++v)
    { HumanizeReader h; h.reset(7001u+v); double lastOff=0; long changes=0; double lastCents=0;
      for (long i=0;i<(long)(30*fs2);++i){ double t=i/fs2; bool sing=std::fmod(t,2.5)<2.2; float x= sing?0.2f:0.0f;
        double off=h.next(a,fs2,x); double c=h.currentCents(); maxC=std::max(maxC,std::abs(c)); sumC+=std::abs(c); cnt++;
        if(sing) maxOff=std::max(maxOff,std::abs(off));
        if (!sing && std::fmod(t,2.5)>2.45) { if(std::abs(off-lastOff)>1) changes++; lastOff=off; }
        if (std::fmod(t,2.5)>2.2 && std::fmod(t,2.5)<2.2001) tOffs[v].push_back(off/fs2*1000);
        lastCents=c; }
      (void)lastCents; (void)changes; }
    printf("HUMANIZE %3.0f %%: Tonhöhe bis %.1f Cent (Mittel %.1f), Versatz bis %.1f ms, Timing Stimme1/2/3 an 3 Stellen: %.0f/%.0f/%.0f  %.0f/%.0f/%.0f  %.0f/%.0f/%.0f ms\n",
      a*100, maxC, sumC/cnt, maxOff/fs2*1000, tOffs[0][2],tOffs[1][2],tOffs[2][2], tOffs[0][5],tOffs[1][5],tOffs[2][5], tOffs[0][8],tOffs[1][8],tOffs[2][8]);
    if (a==0 && (maxC>0.01 || maxOff>0.5)) fails++;
    if (a==1 && (maxC<60 || maxOff/fs2*1000 < 30 || maxOff/fs2*1000 > 115)) fails++;   // doppelt so stark wie v12, Live-Puffer 120 ms
  }
  printf(fails? "%d FEHLER\n":"Alle Modus-Tests bestanden\n", fails);
  return fails;
}
