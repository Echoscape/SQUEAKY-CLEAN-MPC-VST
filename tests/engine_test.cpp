#include "SqueakyEngine.h"
#include <cstdio>
#include <random>
int main(){
  const double sr=44100; const int N=(int)(sr*4);
  std::vector<float> L(N),R(N),oL(N),oR(N); std::mt19937 rng(3); std::normal_distribution<float> nd(0,1);
  std::vector<bool> hitZone(N,false);
  for(int i=0;i<N;i++){ double t=i/sr; double ph=std::fmod(t,0.5); float hit= ph<0.12? (float)(std::sin(2*M_PI*(60+300*std::exp(-ph*40))*ph)*std::exp(-ph*25)*0.8):0.f;
    float noise=nd(rng)*0.003f; L[i]=hit+noise; R[i]=hit*0.9f+nd(rng)*0.003f; hitZone[i]= ph<0.06; }
  auto run=[&](sq::Settings s){ sq::Engine e; e.prepare(sr); for(int i=0;i<N;i+=128){int n=std::min(128,N-i); e.process(&L[i],&R[i],&oL[i],&oR[i],n,s);} return e.latency(); };
  // 1) all gates open -> output == delayed input
  sq::Settings open; open.mode=sq::ModeManual; open.thresholdDb=-200; int lat=run(open); double err=0;
  for(int i=lat;i<N;i++) err=std::max(err,(double)std::fabs(oL[i]-L[i-lat])); printf("reconstruction max error %.2e (latency %d)\n",err,lat);
  // 2) noise gate: quiet gaps cleaned, hits kept
  sq::Settings g; g.mode=sq::ModeNoiseGate; g.rangeDb=-60; run(g);
  double nIn=0,nOut=0,hIn=0,hOut=0; int nc=0,hc=0;
  for(int i=sr;i<N-lat;i++){ double t=std::fmod(i/sr,0.5); if(t>0.3&&t<0.48){nIn+=L[i]*L[i]; nOut+=oL[i+lat]*oL[i+lat]; nc++;} if(hitZone[i]){hIn+=L[i]*L[i]; hOut+=oL[i+lat]*oL[i+lat]; hc++;} }
  printf("noise between hits: %.1f dB -> %.1f dB | hits: %.1f dB -> %.1f dB\n",10*log10(nIn/nc),10*log10(nOut/nc+1e-20),10*log10(hIn/hc),10*log10(hOut/hc));
  for (int m : {1,2,3}) { sq::Settings x; x.mode=m; x.rangeDb=-60; run(x);
    double a=0,b=0,c=0,d=0; int k=0,h=0;
    for(int i=sr;i<N-lat;i++){ double t=std::fmod(i/sr,0.5); if(t>0.3&&t<0.48){a+=L[i]*L[i]; b+=oL[i+lat]*oL[i+lat]; k++;} if(hitZone[i]){c+=L[i]*L[i]; d+=oL[i+lat]*oL[i+lat]; h++;} }
    printf("mode %d: gaps %.1f -> %.1f dB, hits %.2f -> %.2f dB\n", m, 10*log10(a/k), 10*log10(b/k+1e-20), 10*log10(c/h), 10*log10(d/h)); }
  // 3) invert outputs what's removed (gated + removed == input)
  std::vector<float> gL(oL); sq::Settings inv=g; inv.invert=true; run(inv); err=0;
  for(int i=lat;i<N;i++) err=std::max(err,(double)std::fabs(gL[i]+oL[i]-L[i-lat])); printf("gated + removed == input: max error %.2e\n",err);
}
