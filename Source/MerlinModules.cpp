#include "MerlinModules.h"

void PsdLogMap::rebuild(double sr)
{
    mappedSampleRate=sr;
    ++axisVersionCount;
    const float binHz=(float)sr/(float)MerlinHost::PSD_FFT_SIZE;
    // 160 points log de 20 Hz au haut de l'axe (20 kHz, ou Nyquist si étendu)
    const float ratio=(extendedAxis ? topHz(sr) : 20000.f)/20.f;
    const float stepOct=std::log2(ratio)/(float)(N-1);
    for(int p=0;p<N;++p){
        const float f=20.f*std::pow(ratio,(float)p/(float)(N-1));
        const float lo=f*std::pow(2.f,-stepOct*0.5f)/binHz, hi=f*std::pow(2.f,stepOct*0.5f)/binHz;
        if(hi-lo>1.5f){                      // plusieurs bins : max de la plage
            binLo[p]=juce::jlimit(1,MerlinHost::PSD_NUM_BINS-2,(int)std::floor(lo));
            binHi[p]=juce::jlimit(binLo[p]+1,MerlinHost::PSD_NUM_BINS-1,(int)std::ceil(hi));
            binFrac[p]=-1.f;
        } else {                             // graves : interpolation entre deux bins
            const float fb=juce::jlimit(1.f,(float)MerlinHost::PSD_NUM_BINS-2.f,f/binHz);
            binLo[p]=(int)std::floor(fb); binHi[p]=binLo[p]+1;
            binFrac[p]=fb-(float)binLo[p];
        }
    }
}

bool PsdLogMap::read(MerlinHost& proc, float* outDb)
{
    const double sr=proc.getCurrentSampleRate();
    if(sr>0.0 && sr!=mappedSampleRate) rebuild(sr);
    if(mappedSampleRate<=0.0) return false;
    proc.getPSDData(psd, MerlinHost::PSD_NUM_BINS);
    for(int p=0;p<N;++p){
        if(binFrac[p]<0.f){
            float db=-120.f;
            for(int b=binLo[p];b<binHi[p];++b) db=juce::jmax(db,psd[b]);
            outDb[p]=db;
        } else {
            outDb[p]=psd[binLo[p]]+(psd[binHi[p]]-psd[binLo[p]])*binFrac[p];
        }
    }
    return true;
}

bool PsdLogMap::readAt(MerlinHost& proc, double timeMs, float* outDb)
{
    const double sr=proc.getCurrentSampleRate();
    if(sr>0.0 && sr!=mappedSampleRate) rebuild(sr);
    if(mappedSampleRate<=0.0) return false;
    if(!proc.getPSDAt(timeMs, psd, MerlinHost::PSD_NUM_BINS)) proc.getPSDData(psd, MerlinHost::PSD_NUM_BINS);
    for(int p=0;p<N;++p){
        if(binFrac[p]<0.f){
            float db=-120.f;
            for(int b=binLo[p];b<binHi[p];++b) db=juce::jmax(db,psd[b]);
            outDb[p]=db;
        } else {
            outDb[p]=psd[binLo[p]]+(psd[binHi[p]]-psd[binLo[p]])*binFrac[p];
        }
    }
    return true;
}
