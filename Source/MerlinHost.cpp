#include "MerlinHost.h"
#include "ScopeHost.h"
#include <cmath>

// après les bandes de base : bandes ultrasoniques (même pas), retenues
// seulement si la fréquence d'échantillonnage permet de les mesurer
const float MerlinHost::BAND_FREQS_15[N_BANDS_15+N_EXTRA_15] = {
    25.f,40.f,63.f,100.f,160.f,250.f,400.f,630.f,
    1000.f,1600.f,2500.f,4000.f,6300.f,10000.f,16000.f,
    25000.f,40000.f,63000.f
};
const float MerlinHost::BAND_FREQS_31[N_BANDS_31+N_EXTRA_31] = {
    20.f,25.f,31.5f,40.f,50.f,63.f,80.f,100.f,125.f,160.f,200.f,250.f,315.f,400.f,500.f,
    630.f,800.f,1000.f,1250.f,1600.f,2000.f,2500.f,3150.f,4000.f,5000.f,6300.f,8000.f,
    10000.f,12500.f,16000.f,20000.f,
    25000.f,31500.f,40000.f,50000.f,63000.f,80000.f
};
const float MerlinHost::BAND_FREQS_62[N_BANDS_62+N_EXTRA_62] = {
    20.f,22.4f,25.f,28.f,31.5f,35.5f,40.f,45.f,50.f,56.f,63.f,71.f,
    80.f,90.f,100.f,112.f,125.f,140.f,160.f,180.f,200.f,224.f,250.f,280.f,
    315.f,355.f,400.f,450.f,500.f,560.f,630.f,710.f,800.f,900.f,1000.f,1120.f,
    1250.f,1400.f,1600.f,1800.f,2000.f,2240.f,2500.f,2800.f,3150.f,3550.f,4000.f,4500.f,
    5000.f,5600.f,6300.f,7100.f,8000.f,9000.f,10000.f,11200.f,12500.f,14000.f,16000.f,18000.f,
    20000.f,22400.f,
    25000.f,28000.f,31500.f,35500.f,40000.f,45000.f,50000.f,56000.f,63000.f,71000.f,80000.f,90000.f
};

void MerlinHost::BandFilter::design(float fc, float fs, float Q)
{
    fc = juce::jlimit(10.f, fs*0.45f, fc);
    const float w0    = juce::MathConstants<float>::twoPi * fc / fs;
    const float sw    = std::sin(w0), cw = std::cos(w0);
    const float alpha = sw / (2.f*Q);
    const float a0i   = 1.f / (1.f+alpha);
    b0 = alpha*a0i; b1 = 0.f; b2 = -alpha*a0i;
    a1 = -2.f*cw*a0i; a2 = (1.f-alpha)*a0i;
    reset();
}
float MerlinHost::BandFilter::process(float x)
{
    float y = b0*x + b1*x1 + b2*x2 - a1*y1 - a2*y2;
    x2=x1; x1=x; y2=y1; y1=y;
    return y;
}

// Crossover Butterworth 2nd ordre (RBJ cookbook, Q=1/sqrt(2)) — séparation
// grave/médium/aigu pour le vectorscope multi-bande. Purement analytique
// (n'affecte pas le signal de sortie), donc pas besoin d'une paire
// Linkwitz-Riley à sommation plate : un simple Butterworth par bande suffit.
void MerlinHost::XoverFilter::designLP(float fc, float fs)
{
    fc = juce::jlimit(10.f, fs*0.45f, fc);
    const float w0=juce::MathConstants<float>::twoPi*fc/fs;
    const float sw=std::sin(w0), cw=std::cos(w0);
    const float alpha=sw/(2.f*0.70710678f);
    const float a0i=1.f/(1.f+alpha);
    b0=(1.f-cw)*0.5f*a0i; b1=(1.f-cw)*a0i; b2=(1.f-cw)*0.5f*a0i;
    a1=-2.f*cw*a0i; a2=(1.f-alpha)*a0i;
    reset();
}
void MerlinHost::XoverFilter::designHP(float fc, float fs)
{
    fc = juce::jlimit(10.f, fs*0.45f, fc);
    const float w0=juce::MathConstants<float>::twoPi*fc/fs;
    const float sw=std::sin(w0), cw=std::cos(w0);
    const float alpha=sw/(2.f*0.70710678f);
    const float a0i=1.f/(1.f+alpha);
    b0=(1.f+cw)*0.5f*a0i; b1=-(1.f+cw)*a0i; b2=(1.f+cw)*0.5f*a0i;
    a1=-2.f*cw*a0i; a2=(1.f-alpha)*a0i;
    reset();
}
float MerlinHost::XoverFilter::process(float x)
{
    float y = b0*x + b1*x1 + b2*x2 - a1*y1 - a2*y2;
    x2=x1; x1=x; y2=y1; y1=y;
    return y;
}

MerlinHost::MerlinHost (ScopeHost& s)
    : scopeHostR (s)
{
    for (int b=0;b<2;++b) {
        std::fill(std::begin(bandBufDB[b]),std::end(bandBufDB[b]),-120.f);
        std::fill(std::begin(sideBufDB[b]),std::end(sideBufDB[b]),-120.f);
        std::fill(std::begin(corrBuf[b]),  std::end(corrBuf[b]),   0.f);
        std::fill(std::begin(panBuf[b]),   std::end(panBuf[b]),    0.f);
    }
    std::fill(std::begin(momBuf),std::end(momBuf),-120.f);
    std::fill(std::begin(stBuf), std::end(stBuf), -120.f);
    std::fill(std::begin(corrAccLL),std::end(corrAccLL),0.f);
    std::fill(std::begin(corrAccRR),std::end(corrAccRR),0.f);
    std::fill(std::begin(corrAccLR),std::end(corrAccLR),0.f);
}
MerlinHost::~MerlinHost() {}

void MerlinHost::prepareToPlay(double sampleRate, int samplesPerBlock)
{
    // Lot 3 (audit) : tampon de process() prepare ici (avant : alloue par le thread audio au premier
    // bloc apres l'affichage d'un module) ; l'agrandissement dans process() ne reste qu'en secours
    scratch.setSize (2, juce::jmax (8192, samplesPerBlock * 2), false, true, false);
    currentSampleRate = sampleRate;
    updateAtmosMap();
    crestChunkLen = juce::jmax(64, juce::roundToInt(sampleRate*0.05));   // CREST : tranches de 50 ms
    crestBands = 0;                                                      // anneau vidé au prochain bloc
    setNumActiveBands(bandMode);   // bandes jusqu'à la moitié de la nouvelle fréquence (+ filtres)
    auditionStatesConfigBands=-1;  // écoute : filtres à refaire pour la nouvelle fréquence d'échantillonnage
    for(auto& st : auditionStates) st.designed=false;
    rmsCoeff    = 1.f - std::exp(-1.f / (0.3f*(float)sampleRate));
    holdRelease = std::exp(-1.f        / (0.8f*(float)sampleRate));

    // Pondération K (BS.1770-4) — coefficients redessinés pour le sample rate réel
    designKWeighting((float)sampleRate);
    kBlockSumL=kBlockSumR=0.f;

    // Fenêtres momentanée (400ms) / court-terme (3000ms) en nombre de blocs
    // VU_EXPORT_INTERVAL — calculées pour correspondre à une durée réelle fixe
    // quel que soit le sample rate (corrige les fenêtres ~65ms/~480ms précédentes)
    const float frameSec=(float)VU_EXPORT_INTERVAL/(float)sampleRate;
    momFramesActive=juce::jlimit(1,MOM_FRAMES_MAX,(int)std::round(0.400f/frameSec));
    stFramesActive =juce::jlimit(1,ST_FRAMES_MAX, (int)std::round(3.000f/frameSec));

    // Blocs de gating : 100ms (intégré) et 1s (LRA), en échantillons audio
    integBlockSamples=juce::jmax(1,(int)std::round(0.100*sampleRate));
    lraBlockSamples  =juce::jmax(1,(int)std::round(1.000*sampleRate));

    resetLoudness();
    runPeakL=runPeakR=vuRmsAccL=vuRmsAccR=0.f;
    vuHoldL=vuHoldR=0.f; vuHoldFrameL=vuHoldFrameR=0;
    tpL=tpR=0.f;
    tpDetL.reset(); tpDetR.reset();
    for (int b=0;b<2;++b) {
        std::fill(std::begin(bandBufDB[b]),std::end(bandBufDB[b]),-120.f);
        std::fill(std::begin(sideBufDB[b]),std::end(sideBufDB[b]),-120.f);
        std::fill(std::begin(corrBuf[b]),  std::end(corrBuf[b]),   0.f);
        std::fill(std::begin(panBuf[b]),   std::end(panBuf[b]),    0.f);
    }
    // Reset accumulateurs corrélation/panorama
    std::fill(std::begin(corrAccLL),std::end(corrAccLL),0.f);
    std::fill(std::begin(corrAccRR),std::end(corrAccRR),0.f);
    std::fill(std::begin(corrAccLR),std::end(corrAccLR),0.f);
    decimAccL=decimAccR=0.f;
    for(int i=0;i<numActiveBands;++i){ corrL[i].reset(); corrR[i].reset(); }

    updateCounter=vuExportCounter=decimCounter=0;
    std::fill(std::begin(scopeBuf.L),std::end(scopeBuf.L),0.f);
    std::fill(std::begin(scopeBuf.R),std::end(scopeBuf.R),0.f);
    scopeBuf.writePos=0;
    scopeTotal.store(0, std::memory_order_release);
    std::fill(std::begin(vectorBuf),std::end(vectorBuf),VectorPoint{0.f,0.f});
    vectorWrite=vectorCount=0; vectorTotal=0;
    mbLowL.designLP(MB_XOVER_LO,(float)sampleRate);  mbLowR.designLP(MB_XOVER_LO,(float)sampleRate);
    mbHighL.designHP(MB_XOVER_HI,(float)sampleRate); mbHighR.designHP(MB_XOVER_HI,(float)sampleRate);
    mbMidHpL.designHP(MB_XOVER_LO,(float)sampleRate); mbMidHpR.designHP(MB_XOVER_LO,(float)sampleRate);
    mbMidLpL.designLP(MB_XOVER_HI,(float)sampleRate); mbMidLpR.designLP(MB_XOVER_HI,(float)sampleRate);
    for(int b=0;b<3;++b){
        std::fill(std::begin(mbVectorBuf[b]),std::end(mbVectorBuf[b]),VectorPoint{0.f,0.f});
        mbVectorWrite[b]=mbVectorCount[b]=0;
    }

    // ── PSD : reset du ring-buffer FFT et recalcul du coefficient de lissage ──
    std::fill(std::begin(psdRing),std::end(psdRing),0.f);
    psdRingWrite=0; psdSamplesAcc=0;
    std::fill(std::begin(psdAvgLin),std::end(psdAvgLin),0.f);
    for(int b=0;b<2;++b) std::fill(std::begin(psdBuf[b]),std::end(psdBuf[b]),0.f);
    {
        const float frameInterval=(float)PSD_HOP/(float)sampleRate; // intervalle entre deux trames FFT
        const float avgTau=0.3f;                                     // constante de lissage ~300ms (façon Welch)
        psdAlpha=1.f-std::exp(-frameInterval/avgTau);
        // son coupé : retombée rapide (~108 dB/s au lieu de ~14 dB/s, qui
        // laissait une traîne de 5 s sur les spectrogrammes)
        psdAlphaFast=1.f-std::exp(-frameInterval/0.04f);
    }
}
void MerlinHost::releaseResources() {}

// Filtre d'interpolation x4 de l'ITU-R BS.1770-4, annexe 2 (tableau 1) :
// 4 phases de 12 coefficients ; les phases 0/3 et 1/2 sont symétriques.
float MerlinHost::TruePeakDetector::process(float x) noexcept
{
    static constexpr float coef[4][12] = {
        {  0.0017089843750f,  0.0109863281250f, -0.0196533203125f,  0.0332031250000f, -0.0594482421875f,  0.1373291015625f,
           0.9721679687500f, -0.1022949218750f,  0.0476074218750f, -0.0266113281250f,  0.0148925781250f, -0.0083007812500f },
        { -0.0291748046875f,  0.0292968750000f, -0.0517578125000f,  0.0891113281250f, -0.1665039062500f,  0.4650878906250f,
           0.7797851562500f, -0.2003173828125f,  0.1015625000000f, -0.0582275390625f,  0.0330810546875f, -0.0189208984375f },
        { -0.0189208984375f,  0.0330810546875f, -0.0582275390625f,  0.1015625000000f, -0.2003173828125f,  0.7797851562500f,
           0.4650878906250f, -0.1665039062500f,  0.0891113281250f, -0.0517578125000f,  0.0292968750000f, -0.0291748046875f },
        { -0.0083007812500f,  0.0148925781250f, -0.0266113281250f,  0.0476074218750f, -0.1022949218750f,  0.9721679687500f,
           0.1373291015625f, -0.0594482421875f,  0.0332031250000f, -0.0196533203125f,  0.0109863281250f,  0.0017089843750f },
    };
    // fenêtre circulaire doublée : hist[pos+1 .. pos+12] = 12 derniers échantillons
    pos = (pos + 1) % 12;
    hist[pos] = hist[pos + 12] = x;
    const float* w = hist + pos + 1;
    float peak = std::abs(x);
    for (const auto& c : coef)
    {
        float s = 0.f;
        for (int k = 0; k < 12; ++k) s += c[k] * w[k];
        peak = juce::jmax(peak, std::abs(s));
    }
    return peak;
}

void MerlinHost::resetLoudness()
{
    loudnessResetCount.fetch_add(1);
    integratedLufs=-120.f; lraValue=0.f;
    momHead=stHead=0; momSum=stSum=0.f;
    std::fill(std::begin(momBuf),std::end(momBuf),0.f);
    std::fill(std::begin(stBuf), std::end(stBuf), 0.f);
    std::fill(std::begin(integHist),std::end(integHist),0.f);
    std::fill(std::begin(lraHist),  std::end(lraHist),  0.f);
    integBlockCounter=lraBlockCounter=0;
    kPreL.reset(); kPreR.reset(); kRlbL.reset(); kRlbR.reset();
    kBlockSumL=kBlockSumR=0.f;
    juce::SpinLock::ScopedTryLockType sl(vuLock);
    if(sl.isLocked()){
        loudExport.momentary=loudExport.shortTerm=loudExport.integrated=-120.f;
        loudExport.lra=0.f;
    }
}

void MerlinHost::setNumActiveBands(int mode)
{
    bandMode = mode==62 ? 62 : mode==15 ? 15 : 31;
    // bandes ultrasoniques tant que le filtre peut les concevoir (fc <= 0,45 fs) :
    // l'axe va alors jusqu'à la moitié de la fréquence d'échantillonnage
    const int extra = bandMode==62 ? N_EXTRA_62 : bandMode==15 ? N_EXTRA_15 : N_EXTRA_31;
    const float* F=getBandFreqs();
    int n=bandMode;
    while(n<bandMode+extra && F[n]<=0.45f*(float)currentSampleRate) ++n;
    numActiveBands=n;
    rebuildFilters(); decimCounter=0;
    for(int b=0;b<2;++b){
        std::fill(std::begin(bandBufDB[b]),std::end(bandBufDB[b]),-120.f);
        std::fill(std::begin(sideBufDB[b]),std::end(sideBufDB[b]),-120.f);
    }
    // rebuildFilters() a déjà redesigné et resetté corrL/R
    std::fill(std::begin(corrAccLL),std::end(corrAccLL),0.f);
    std::fill(std::begin(corrAccRR),std::end(corrAccRR),0.f);
    std::fill(std::begin(corrAccLR),std::end(corrAccLR),0.f);
    decimAccL=decimAccR=0.f;
}
void MerlinHost::setAnalysisMode(AnalysisMode m)
{
    analysisMode=m;
    for(int i=0;i<numActiveBands;++i){
        filtersA[i].reset(); filtersB[i].reset();
        corrL[i].reset();    corrR[i].reset();
    }
    for(int b=0;b<2;++b){
        std::fill(std::begin(bandBufDB[b]),std::end(bandBufDB[b]),-120.f);
        std::fill(std::begin(sideBufDB[b]),std::end(sideBufDB[b]),-120.f);
    }
    std::fill(std::begin(corrAccLL),std::end(corrAccLL),0.f);
    std::fill(std::begin(corrAccRR),std::end(corrAccRR),0.f);
    std::fill(std::begin(corrAccLR),std::end(corrAccLR),0.f);
}

void MerlinHost::rebuildFilters()
{
    float Q = (bandMode==62)?8.65f:(bandMode==15)?2.87f:4.32f;
    const float* F=getBandFreqs();
    // La décimation (1 échantillon sur N) a été retirée : elle décalait les
    // fréquences réelles mesurées (bande "400 Hz" répondant en réalité à du
    // 200 Hz) et, pire, rendait les bandes hautes en 62 bandes impossibles à
    // concevoir correctement (leur fréquence dépassait le Nyquist effectif
    // après décimation, d'où le plateau plat au-delà de ~5k6 Hz). Le coût CPU
    // réel d'un banc de 62 filtres biquad à pleine fréquence est négligeable,
    // donc on conçoit désormais tout à la fréquence d'échantillonnage réelle.
    for(int i=0;i<numActiveBands;++i){
        filtersA[i].design(F[i],(float)currentSampleRate,Q);
        filtersB[i].design(F[i],(float)currentSampleRate,Q);
        corrL[i].design   (F[i],(float)currentSampleRate,Q);  // design() appelle reset()
        corrR[i].design   (F[i],(float)currentSampleRate,Q);
    }
    // Coefficient EMA corrélation/panorama — constante de temps 150 ms
    const float updateRate = juce::jmax(1.f,(float)currentSampleRate);
    corrAlpha = 1.f - std::exp(-1.f / (0.150f * updateRate));
}

void MerlinHost::processBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer&)
{
    // Sans ça, les états internes des filtres (bandpass du spectre, corrélation,
    // peakAcc) qui s'éteignent en silence tombent en dénormalisés — le CPU
    // ralentit alors radicalement (jusqu'à 100x sur certains x86) tant que ces
    // valeurs restent coincées entre le plancher normal et zéro exact.
    juce::ScopedNoDenormals noDenormals;
    if(! measuring.load(std::memory_order_relaxed)) return;   // mesures arrêtées (bouton de l'en-tête)
    const int numSamples  = buffer.getNumSamples();
    const int numChannels = buffer.getNumChannels();
    const float* L = buffer.getReadPointer(0);
    const float* R = (numChannels>1)?buffer.getReadPointer(1):L;
    const int   nBands = numActiveBands;
    const auto  mode   = analysisMode;
    const float rc=rmsCoeff, hrl=holdRelease, rel=RELEASE_ALPHA;
    const bool isSide=(mode==AnalysisMode::Side), isMS=(mode==AnalysisMode::MS);

    // ── Oscilloscope : anneau sans verrou ─────────────────────────────────
    // (avec un verrou "try", un bloc entier était perdu quand l'interface
    // lisait au même moment : saut dans l'onde, très visible sur les basses)
    {
        int wp=scopeBuf.writePos;
        for(int s=0;s<numSamples;++s){
            scopeBuf.L[wp] = L[s];
            scopeBuf.R[wp] = (numChannels>1)?R[s]:L[s];
            wp = (wp+1) & (SCOPE_SIZE-1);
        }
        scopeBuf.writePos=wp;
        scopeTotal.store(scopeTotal.load(std::memory_order_relaxed)+(juce::uint64)numSamples, std::memory_order_release);   // anneau : position = total modulo SCOPE_SIZE
    }

    // ── Atmos (v1.81.82) : crête et efficace de chaque enceinte du bus ──────
    if(numSamples>0)
    {
        const float k=1.f-std::exp(-(float)numSamples/(float)(juce::jmax(1.0, currentSampleRate)*0.3));
        for(int e=0;e<kAtmosCh;++e)
        {
            const int ch=atmosIdx[e];
            if(ch<0 || ch>=numChannels) continue;
            const float* x=buffer.getReadPointer(ch);
            float pk=0.f, ss=0.f;
            for(int s=0;s<numSamples;++s){ const float a=std::abs(x[s]); pk=juce::jmax(pk, a); ss+=x[s]*x[s]; }
            if(pk>atmosPeakAcc[e].load(std::memory_order_relaxed)) atmosPeakAcc[e].store(pk, std::memory_order_relaxed);
            const float ms=atmosMs[e].load(std::memory_order_relaxed);
            atmosMs[e].store(ms+k*(ss/(float)numSamples-ms), std::memory_order_relaxed);
        }
    }

    // ── Bit Meter (v1.81.50) : signe + valeur absolue à l'échelle 32 bits ────
    // (bit 31 = un échantillon négatif ; bits 30..0 = |x|, 1.0 = 2^31, le bit 30
    // vaut donc -6 dBFS). Comme les bit meters du commerce : les bits hauts ne
    // s'allument qu'avec le niveau, une source 16 bits laisse les 16 bits bas à
    // 0, une source 24 bits les 8 derniers. (Le complément à deux allumait tous
    // les bits hauts à chaque passage par zéro.)
    if(bitMeterWanted.load(std::memory_order_relaxed))
    {
        const auto toBits=[](float x){
            const double v=juce::jmin(2147483647.0, std::abs((double)x)*2147483648.0);
            return (juce::uint32)std::llrint(v) | (x<0.f ? 0x80000000u : 0u);
        };
        juce::uint32 orL=0u, andL=0xFFFFFFFFu, orR=0u, andR=0xFFFFFFFFu;
        juce::uint64 over=0;
        for(int s=0;s<numSamples;++s){
            const juce::uint32 ul=toBits(L[s]), ur=toBits(R[s]);
            orL|=ul; andL&=ul; orR|=ur; andR&=ur;
            if(std::abs(L[s])>1.f) ++over;
            if(numChannels>1 && std::abs(R[s])>1.f) ++over;
        }
        bitOrL.fetch_or(orL, std::memory_order_relaxed);  bitAndL.fetch_and(andL, std::memory_order_relaxed);
        bitOrR.fetch_or(orR, std::memory_order_relaxed);  bitAndR.fetch_and(andR, std::memory_order_relaxed);
        if(over>0) bitOverCount.fetch_add(over, std::memory_order_relaxed);
    }

    for(int s=0;s<numSamples;++s)
    {
        const float l=L[s], r=R[s];
        const float al=std::abs(l), ar=std::abs(r);

        if(al>runPeakL) runPeakL=al;
        if(ar>runPeakR) runPeakR=ar;
        vuRmsAccL += rc*(l*l-vuRmsAccL);
        vuRmsAccR += rc*(r*r-vuRmsAccR);

        // Pondération K (BS.1770-4) pour la mesure LUFS — chaîne séparée du
        // RMS brut ci-dessus, qui reste non pondéré pour le VU mètre
        const float klPre=kPreL.process(l), krPre=kPreR.process(r);
        const float klW  =kRlbL.process(klPre), krW=kRlbR.process(krPre);
        kBlockSumL += klW*klW;
        kBlockSumR += krW*krW;

        if(al>=vuHoldL){vuHoldL=al;vuHoldFrameL=VU_HOLD_SAMPLES;}
        else if(vuHoldFrameL>0) --vuHoldFrameL;
        else vuHoldL*=hrl;
        if(ar>=vuHoldR){vuHoldR=ar;vuHoldFrameR=VU_HOLD_SAMPLES;}
        else if(vuHoldFrameR>0) --vuHoldFrameR;
        else vuHoldR*=hrl;
        // vrai true peak (interpolation x4) et dépassements > 0 dBTP
        const float tpl=tpDetL.process(l), tpr=tpDetR.process(r);
        tpL=(tpl>tpL)?tpl:tpL*TP_DECAY;
        tpR=(tpr>tpR)?tpr:tpR*TP_DECAY;
        if(tpl>1.f) tpOverL.store(true,std::memory_order_relaxed);
        if(tpr>1.f) tpOverR.store(true,std::memory_order_relaxed);

        if(++vuExportCounter>=VU_EXPORT_INTERVAL){vuExportCounter=0;updateVuExport();}

        // Filterbank spectre et corrélation/panorama — traités à chaque
        // échantillon (plus de décimation, voir note dans rebuildFilters()).
        const float mid=(l+r)*0.5f, side=(l-r)*0.5f;
        const float inA=isSide?side:mid;

        for(int b=0;b<nBands;++b){
            const float yA=filtersA[b].process(inA), sqA=yA*yA;
            filtersA[b].peakAcc=(sqA>filtersA[b].peakAcc)?sqA:filtersA[b].peakAcc*rel;
            crestAccSum[b]+=sqA;                                   // CREST : énergie et crête de la tranche
            if(sqA>crestAccMax[b]) crestAccMax[b]=sqA;
            if(isMS){
                const float yB=filtersB[b].process(side), sqB=yB*yB;
                filtersB[b].peakAcc=(sqB>filtersB[b].peakAcc)?sqB:filtersB[b].peakAcc*rel;
            }
        }
        {
            const float ca=corrAlpha, cb=1.f-ca;
            for(int b=0;b<nBands;++b){
                const float yL=corrL[b].process(l);
                const float yR=corrR[b].process(r);
                corrAccLL[b] = corrAccLL[b]*cb + yL*yL*ca;
                corrAccRR[b] = corrAccRR[b]*cb + yR*yR*ca;
                corrAccLR[b] = corrAccLR[b]*cb + yL*yR*ca;
            }
        }
        if(++updateCounter>=UPDATE_INTERVAL){updateCounter=0;updateLevels();}
        if(++crestCount>=crestChunkLen){ crestCount=0; pushCrestChunk(nBands); }
    }

    // ── Vectorscope : écriture batch (1 échantillon sur 4) ───────────────
    {
        juce::SpinLock::ScopedTryLockType sl(vectorLock);
        if(sl.isLocked()){
            for(int s=0;s<numSamples;s+=4){
                const float mv=(L[s]+(numChannels>1?R[s]:L[s]))*0.5f;
                const float sv=(L[s]-(numChannels>1?R[s]:L[s]))*0.5f;
                vectorBuf[vectorWrite]={mv,sv};
                vectorWrite=(vectorWrite+1)%VECTOR_SIZE;
                if(vectorCount<VECTOR_SIZE) ++vectorCount;
                ++vectorTotal;
            }
        }
    }

    // ── Vectorscope multi-bande : crossover grave/médium/aigu, écriture
    // batch (1 échantillon sur 4) — les filtres tournent sur tous les
    // échantillons (état continu), seule l'écriture dans le ring-buffer
    // est décimée.
    {
        juce::SpinLock::ScopedTryLockType sl(mbVectorLock);
        const bool locked=sl.isLocked();
        for(int s=0;s<numSamples;++s){
            const float l=L[s], r=(numChannels>1)?R[s]:L[s];
            const float lowL=mbLowL.process(l),   lowR=mbLowR.process(r);
            const float highL=mbHighL.process(l), highR=mbHighR.process(r);
            const float midL=mbMidLpL.process(mbMidHpL.process(l));
            const float midR=mbMidLpR.process(mbMidHpR.process(r));
            if(locked && (s&3)==0){
                auto write=[&](int band,float bl,float br){
                    mbVectorBuf[band][mbVectorWrite[band]]={(bl+br)*0.5f,(bl-br)*0.5f};
                    mbVectorWrite[band]=(mbVectorWrite[band]+1)%MB_VECTOR_SIZE;
                    if(mbVectorCount[band]<MB_VECTOR_SIZE) ++mbVectorCount[band];
                };
                write(0,lowL,lowR); write(1,midL,midR); write(2,highL,highR);
            }
        }
    }

    // ── Densité spectrale (PSD) : alimentation du ring-buffer FFT ─────────
    // horloge audio -> heure murale : le dernier échantillon du paquet arrive
    // « maintenant » ; écart lissé (les rappels audio sont irréguliers)
    const double psdSr=juce::jmax(1.0, currentSampleRate);
    {
        const double wall=juce::Time::getMillisecondCounterHiRes();
        const double measured=wall-(double)(psdSampleClock+numSamples)*1000.0/psdSr;
        if(psdClockSr!=psdSr || std::abs(measured-psdClockOffsetMs)>150.0){ psdClockOffsetMs=measured; psdClockSr=psdSr; }
        else psdClockOffsetMs+=(measured-psdClockOffsetMs)*0.01;
    }
    // Stereogram : calcul seulement si le module l'a lu dans la dernière seconde
    const bool stereoOn=juce::Time::getMillisecondCounterHiRes()-stereoUseMs.load(std::memory_order_relaxed)<1000.0;
    for(int s=0;s<numSamples;++s){
        psdRing[psdRingWrite] = (numChannels>1) ? (L[s]+R[s])*0.5f : L[s];
        stRingL[psdRingWrite] = L[s];
        stRingR[psdRingWrite] = (numChannels>1) ? R[s] : L[s];
        psdRingWrite=(psdRingWrite+1)%PSD_FFT_SIZE;
        if(++psdSamplesAcc>=PSD_HOP){
            psdSamplesAcc=0;
            psdFrameMs=(double)(psdSampleClock+s+1)*1000.0/psdSr+psdClockOffsetMs;
            computePSDFrame();
            if(stereoOn) computeStereoFrame();
        }
    }
    psdSampleClock+=numSamples;

    // ── Écoute d'une bande (plugin seulement, comme Merlin MTR) ───────────
    // placée après les mesures : elles lisent toujours le signal d'origine
    const uint64_t aMask = AppMode::isPlugin ? auditionMask.load(std::memory_order_relaxed) : 0ULL;
    if(aMask != 0ULL)
    {
        float* outL = buffer.getWritePointer(0);
        float* outR = (numChannels>1) ? buffer.getWritePointer(1) : nullptr;
        // résolution de bandes changée : fréquences centrales différentes, filtres à refaire
        if(auditionStatesConfigBands != numActiveBands){
            for(int i=0;i<N_BANDS;++i) auditionStates[i].designed=false;
            auditionStatesConfigBands = numActiveBands;
        }
        int activeList[N_BANDS]; int nActive=0;
        for(int b=0;b<nBands && b<64; ++b)
            if(aMask & bandBit(b)) activeList[nActive++]=b;

        const float Q=(bandMode==62)?6.f:(bandMode==15)?2.f:3.f;
        for(int k=0;k<nActive;++k){
            auto& st = auditionStates[activeList[k]];
            if(!st.designed){
                const float fc=getBandFreqs()[activeList[k]];
                const float gv=std::tan(juce::MathConstants<float>::pi*fc/(float)currentSampleRate);
                const float kk=1.f/Q;
                st.a1=1.f/(1.f+gv*(gv+kk));
                st.a2=gv*st.a1;
                st.a3=gv*st.a2;
                st.g=gv; st.makeup=kk;
                st.ic1L=st.ic2L=st.ic1R=st.ic2R=0.f;
                st.designed=true;
            }
        }
        // plusieurs bandes : somme compensée en 1/racine(n)
        const float norm = (nActive>1) ? 1.f/std::sqrt((float)nActive) : 1.f;
        for(int s=0;s<numSamples;++s){
            float sumL=0.f, sumR=0.f;
            for(int k=0;k<nActive;++k){
                auto& st = auditionStates[activeList[k]];
                {
                    const float v3=L[s]-st.ic2L;
                    const float v1=st.a1*st.ic1L+st.a2*v3;
                    const float v2=st.ic2L+st.a2*st.ic1L+st.a3*v3;
                    st.ic1L=2.f*v1-st.ic1L; st.ic2L=2.f*v2-st.ic2L;
                    sumL += v1*st.makeup;
                }
                if(outR){
                    const float v3=R[s]-st.ic2R;
                    const float v1=st.a1*st.ic1R+st.a2*v3;
                    const float v2=st.ic2R+st.a2*st.ic1R+st.a3*v3;
                    st.ic1R=2.f*v1-st.ic1R; st.ic2R=2.f*v2-st.ic2R;
                    sumR += v1*st.makeup;
                }
            }
            outL[s]=sumL*norm;
            if(outR) outR[s]=sumR*norm;
        }
    }
    else { for(int i=0;i<N_BANDS;++i) auditionStates[i].designed=false; }
}

void MerlinHost::updateLevels()
{
    auto toDb=[](float acc)->float{
        return (acc<1e-20f)?-120.f:juce::jlimit(-120.f,6.f,10.f*std::log10(acc));
    };
    const bool doSide=(analysisMode==AnalysisMode::MS);
    const int N=numActiveBands;

    // Spectre (identique à l'original)
    const int wBand=1-bandReadIdx.load(std::memory_order_relaxed);
    const int wSide=1-sideReadIdx.load(std::memory_order_relaxed);
    for(int b=0;b<N;++b){
        bandBufDB[wBand][b]=toDb(filtersA[b].peakAcc);
        sideBufDB[wSide][b]=doSide?toDb(filtersB[b].peakAcc):-120.f;
    }
    bandReadIdx.store(wBand,std::memory_order_release);
    sideReadIdx.store(wSide,std::memory_order_release);

    // Export corrélation et panorama par bande
    const int wCorr=1-corrReadIdx.load(std::memory_order_relaxed);
    for(int b=0;b<N;++b){
        const float ll=corrAccLL[b], rr=corrAccRR[b], lr=corrAccLR[b];
        // Corrélation normalisée [-1, +1]
        const float denom=std::sqrt(juce::jmax(1e-30f,ll*rr));
        corrBuf[wCorr][b]=(denom>1e-30f)?juce::jlimit(-1.f,1.f,lr/denom):0.f;
        // Pan énergie : -1=gauche, 0=centre, +1=droite
        const float sumE=ll+rr;
        panBuf[wCorr][b]=(sumE>1e-30f)?(rr-ll)/sumE:0.f;
    }
    for(int b=N;b<N_BANDS;++b){ corrBuf[wCorr][b]=0.f; panBuf[wCorr][b]=0.f; }
    corrReadIdx.store(wCorr,std::memory_order_release);
}

// ── Pondération K (ITU-R BS.1770-4) ─────────────────────────────────────────
// Étage 1 : shelf haute fréquence (~+4dB) — Étage 2 : passe-haut "RLB" (~38Hz)
// Coefficients redérivés depuis les prototypes analogiques de la norme, valides
// pour n'importe quel sample rate (méthode utilisée par les implémentations de
// référence telles que libebur128).
void MerlinHost::designKWeighting(float fs)
{
    {
        const double f0=1681.974450955533, G=3.999843853973347, Q=0.7071752369554196;
        const double K =std::tan(juce::MathConstants<double>::pi*f0/(double)fs);
        const double Vh=std::pow(10.0,G/20.0);
        const double Vb=std::pow(Vh,0.4996667741545416);
        const double a0=1.0+K/Q+K*K;
        const float b0=(float)((Vh+Vb*K/Q+K*K)/a0);
        const float b1=(float)(2.0*(K*K-Vh)/a0);
        const float b2=(float)((Vh-Vb*K/Q+K*K)/a0);
        const float a1=(float)(2.0*(K*K-1.0)/a0);
        const float a2=(float)((1.0-K/Q+K*K)/a0);
        kPreL.b0=b0; kPreL.b1=b1; kPreL.b2=b2; kPreL.a1=a1; kPreL.a2=a2; kPreL.reset();
        kPreR.b0=b0; kPreR.b1=b1; kPreR.b2=b2; kPreR.a1=a1; kPreR.a2=a2; kPreR.reset();
    }
    {
        const double f0=38.13547087602444, Q=0.5003270373238773;
        const double K =std::tan(juce::MathConstants<double>::pi*f0/(double)fs);
        const double a0=1.0+K/Q+K*K;
        const float b0=1.f, b1=-2.f, b2=1.f;
        const float a1=(float)(2.0*(K*K-1.0)/a0);
        const float a2=(float)((1.0-K/Q+K*K)/a0);
        kRlbL.b0=b0; kRlbL.b1=b1; kRlbL.b2=b2; kRlbL.a1=a1; kRlbL.a2=a2; kRlbL.reset();
        kRlbR.b0=b0; kRlbR.b1=b1; kRlbR.b2=b2; kRlbR.a1=a1; kRlbR.a2=a2; kRlbR.reset();
    }
}

// ── Gating BS.1770-4 (intégré : seuil relatif -10 LU) / EBU Tech 3342 (LRA : -20 LU) ──
// Histogramme à bins de 0.1 LU — méthode standard pour un gating à mémoire bornée
// en fonctionnement continu (identique en principe à libebur128 / Insight / Youlean).
void MerlinHost::addGateBlock(float* hist, float lufs)
{
    if(lufs<GATE_MIN_LUFS) return;
    int idx=(int)((lufs-GATE_MIN_LUFS)/GATE_BIN_W);
    idx=juce::jlimit(0,GATE_BINS-1,idx);
    hist[idx]+=1.f;
}
float MerlinHost::gateMeanLUFS(const float* hist, float thresholdLUFS) const
{
    double sumP=0.0, cnt=0.0;
    for(int i=0;i<GATE_BINS;++i){
        if(hist[i]<=0.f) continue;
        const float lufsCenter=GATE_MIN_LUFS+((float)i+0.5f)*GATE_BIN_W;
        if(lufsCenter<thresholdLUFS) continue;
        const double p=std::pow(10.0,(lufsCenter+0.691)/10.0);
        sumP+=p*(double)hist[i]; cnt+=(double)hist[i];
    }
    if(cnt<=0.0) return -120.f;
    return (float)(-0.691+10.0*std::log10(sumP/cnt));
}
float MerlinHost::gatePercentileLUFS(const float* hist, float thresholdLUFS, float fraction) const
{
    double total=0.0;
    for(int i=0;i<GATE_BINS;++i){
        const float lufsCenter=GATE_MIN_LUFS+((float)i+0.5f)*GATE_BIN_W;
        if(lufsCenter>=thresholdLUFS) total+=(double)hist[i];
    }
    if(total<=0.0) return GATE_MIN_LUFS;
    double cum=0.0;
    for(int i=0;i<GATE_BINS;++i){
        const float lufsCenter=GATE_MIN_LUFS+((float)i+0.5f)*GATE_BIN_W;
        if(lufsCenter<thresholdLUFS) continue;
        cum+=(double)hist[i];
        if(cum/total>=(double)fraction) return lufsCenter;
    }
    return GATE_MIN_LUFS;
}
void MerlinHost::recomputeIntegrated()
{
    const float ungated=gateMeanLUFS(integHist,GATE_MIN_LUFS);
    if(ungated<=-119.f){ integratedLufs=-120.f; return; }
    const float relGate=ungated-10.f;   // -10 LU sous la moyenne non-gatée
    integratedLufs=gateMeanLUFS(integHist,juce::jmax(GATE_MIN_LUFS,relGate));
}
void MerlinHost::recomputeLRA()
{
    const float ungated=gateMeanLUFS(lraHist,GATE_MIN_LUFS);
    if(ungated<=-119.f){ lraValue=0.f; return; }
    const float relGate=ungated-20.f;   // -20 LU pour la LRA (EBU Tech 3342)
    const float thr=juce::jmax(GATE_MIN_LUFS,relGate);
    const float p10=gatePercentileLUFS(lraHist,thr,0.10f);
    const float p95=gatePercentileLUFS(lraHist,thr,0.95f);
    lraValue=juce::jmax(0.f,p95-p10);
}

void MerlinHost::updateVuExport()
{
    auto lin2db=[](float v)->float{
        return (v<1e-10f)?-120.f:20.f*std::log10(v);
    };

    // ── Bloc K-pondéré (indépendant du verrou UI — état interne au thread audio) ──
    const float zL=kBlockSumL/(float)VU_EXPORT_INTERVAL;
    const float zR=kBlockSumR/(float)VU_EXPORT_INTERVAL;
    kBlockSumL=kBlockSumR=0.f;
    const float blockPower=zL+zR;   // somme stéréo en puissance (BS.1770 — pas de moyenne en dB)

    const float oldMom=momBuf[momHead];
    momSum-=oldMom; momBuf[momHead]=blockPower; momSum+=blockPower;
    momHead=(momHead+1)%momFramesActive;
    const float momPower=momSum/(float)momFramesActive;
    const float momVal=(momPower>1e-12f)?(-0.691f+10.f*std::log10(momPower)):-120.f;

    const float oldST=stBuf[stHead];
    stSum-=oldST; stBuf[stHead]=blockPower; stSum+=blockPower;
    stHead=(stHead+1)%stFramesActive;
    const float stPower=stSum/(float)stFramesActive;
    const float stVal=(stPower>1e-12f)?(-0.691f+10.f*std::log10(stPower)):-120.f;

    // ── Blocs de gating : intégré toutes les 100ms, LRA toutes les 1s ──────
    integBlockCounter+=VU_EXPORT_INTERVAL;
    if(integBlockCounter>=integBlockSamples){
        integBlockCounter=0;
        addGateBlock(integHist,momVal);
        recomputeIntegrated();
    }
    lraBlockCounter+=VU_EXPORT_INTERVAL;
    if(lraBlockCounter>=lraBlockSamples){
        lraBlockCounter=0;
        addGateBlock(lraHist,stVal);
        recomputeLRA();
    }

    juce::SpinLock::ScopedTryLockType sl(vuLock);
    if(!sl.isLocked()) return;
    vuExport.peakL=lin2db(runPeakL); vuExport.peakR=lin2db(runPeakR);
    runPeakL=runPeakR=0.f;
    vuExport.rmsL=lin2db(std::sqrt(juce::jmax(vuRmsAccL,0.f)));
    vuExport.rmsR=lin2db(std::sqrt(juce::jmax(vuRmsAccR,0.f)));
    vuExport.peakHoldL=lin2db(vuHoldL);
    vuExport.peakHoldR=lin2db(vuHoldR);

    loudExport.momentary=momVal; loudExport.shortTerm=stVal;
    loudExport.integrated=integratedLufs;
    loudExport.truePeakL=lin2db(tpL); loudExport.truePeakR=lin2db(tpR);
    loudExport.lra=lraValue;
}

// CREST (v1.81.68) : une tranche de ~50 ms entre dans l'anneau, puis RMS et
// crête de chaque bande sur la durée choisie (crestWindowSec)
void MerlinHost::pushCrestChunk(int nBands)
{
    if(nBands!=crestBands){   // résolution ou fréquence changées : on repart de zéro
        crestBands=nBands; crestFilled=0; crestHead=0;
        std::fill(std::begin(crestAccSum), std::end(crestAccSum), 0.f);
        std::fill(std::begin(crestAccMax), std::end(crestAccMax), 0.f);
        return;
    }
    std::memcpy(crestChunkSum[crestHead], crestAccSum, sizeof(float)*(size_t)nBands);
    std::memcpy(crestChunkMax[crestHead], crestAccMax, sizeof(float)*(size_t)nBands);
    std::fill(crestAccSum, crestAccSum+nBands, 0.f);
    std::fill(crestAccMax, crestAccMax+nBands, 0.f);
    crestHead=(crestHead+1)%CREST_RING;
    crestFilled=juce::jmin(crestFilled+1, CREST_RING);

    const double sr=currentSampleRate>0.0 ? currentSampleRate : 48000.0;
    const int want=juce::jlimit(1, CREST_RING, juce::roundToInt(crestWindowSec.load(std::memory_order_relaxed)*sr/(double)crestChunkLen));
    const int K=juce::jmin(want, crestFilled);
    const int w=1-crestReadIdx.load(std::memory_order_relaxed);
    for(int b=0;b<nBands;++b){
        double sum=0.0; float mx=0.f;
        for(int k=1;k<=K;++k){
            const int r=(crestHead-k+CREST_RING)%CREST_RING;
            sum+=crestChunkSum[r][b];
            if(crestChunkMax[r][b]>mx) mx=crestChunkMax[r][b];
        }
        const double ms=sum/((double)K*(double)crestChunkLen);
        crestRmsBuf[w][b]=ms<1e-20 ? -120.f : juce::jlimit(-120.f, 6.f, (float)(10.0*std::log10(ms)));
        crestPkBuf [w][b]=mx<1e-20f ? -120.f : juce::jlimit(-120.f, 6.f, 10.f*std::log10(mx));
    }
    crestReadIdx.store(w, std::memory_order_release);
}

bool MerlinHost::getCrestData(float* rmsDb, float* peakDb, int numBands) const
{
    const int r=crestReadIdx.load(std::memory_order_acquire);
    const int n=juce::jmin(numBands, numActiveBands, N_BANDS);
    std::memcpy(rmsDb,  crestRmsBuf[r], (size_t)n*sizeof(float));
    std::memcpy(peakDb, crestPkBuf[r],  (size_t)n*sizeof(float));
    return true;
}

bool MerlinHost::getBandLevels(float* dest,int numBands) const
{
    const int r=bandReadIdx.load(std::memory_order_acquire);
    std::memcpy(dest,bandBufDB[r],(size_t)juce::jmin(numBands,numActiveBands)*sizeof(float));
    return true;
}
bool MerlinHost::getSideLevels(float* dest,int numBands) const
{
    const int r=sideReadIdx.load(std::memory_order_acquire);
    std::memcpy(dest,sideBufDB[r],(size_t)juce::jmin(numBands,numActiveBands)*sizeof(float));
    return true;
}
bool MerlinHost::getBandCorr(float* dest,int numBands) const
{
    if(!dest||numBands<=0) return false;
    const int r=corrReadIdx.load(std::memory_order_acquire);
    std::memcpy(dest,corrBuf[r],(size_t)juce::jmin(numBands,numActiveBands)*sizeof(float));
    return true;
}
bool MerlinHost::getBandPan(float* dest,int numBands) const
{
    if(!dest||numBands<=0) return false;
    const int r=corrReadIdx.load(std::memory_order_acquire);
    std::memcpy(dest,panBuf[r],(size_t)juce::jmin(numBands,numActiveBands)*sizeof(float));
    return true;
}

// ── PSD : une trame FFT toutes les PSD_HOP échantillons (recouvrement 75%) ──
void MerlinHost::computePSDFrame()
{
    // Reconstitue les PSD_FFT_SIZE derniers échantillons dans l'ordre chronologique
    // (psdRingWrite pointe sur l'échantillon le plus ancien, sur le point d'être réécrit)
    for(int i=0;i<PSD_FFT_SIZE;++i)
        psdFFTBuf[i]=psdRing[(psdRingWrite+i)%PSD_FFT_SIZE];
    std::fill(psdFFTBuf+PSD_FFT_SIZE, psdFFTBuf+2*PSD_FFT_SIZE, 0.f);

    psdWindowFn.multiplyWithWindowingTable(psdFFTBuf,(size_t)PSD_FFT_SIZE);
    psdFFT.performFrequencyOnlyForwardTransform(psdFFTBuf);

    // ── Normalisation amplitude → repère ~dBFS ────────────────────────────
    // performFrequencyOnlyForwardTransform() de JUCE renvoie une magnitude
    // brute, NON normalisée (ni par la taille de FFT, ni par le gain du
    // fenêtrage). Sans correction, un signal large bande et fort (master
    // très limité) pousse une grande partie des bins au-dessus de l'échelle
    // dB attendue → ils s'écrasent tous en haut du graphe ("plateau plat").
    // PSD_NORM ramène un sinus plein échelle à ~0dB : 2/N pour repasser en
    // amplitude simple-face, /0.5 pour compenser le gain cohérent de la
    // fenêtre de Hann (sa moyenne vaut exactement 0.5).
    static constexpr float PSD_NORM = 2.f/((float)PSD_FFT_SIZE*0.5f);

    // Double-tampon façon bandBufDB/corrBuf : écrit dans le tampon non lu
    const int w = 1 - psdReadIdx.load(std::memory_order_relaxed);
    for(int b=0;b<PSD_NUM_BINS;++b){
        const float mag=psdFFTBuf[b]*PSD_NORM;
        const float power=mag*mag;
        // moyennage EMA façon Welch ; si la trame tombe à plus de 12 dB sous la
        // moyenne (son arrêté), la moyenne suit vite : pas de longue traîne
        const float a = power < psdAvgLin[b]*0.0631f ? psdAlphaFast : psdAlpha;
        psdAvgLin[b] += (power-psdAvgLin[b])*a;
        psdBuf[w][b]=psdAvgLin[b];
    }
    psdReadIdx.store(w,std::memory_order_release);
    {   // historique daté
        const juce::int64 n=psdHistCount.load(std::memory_order_relaxed);
        const int slot=(int)(n%PSD_HIST);
        psdHistSeq[slot].store(-1, std::memory_order_release);   // en cours d'écriture
        std::memcpy(psdHist[slot], psdAvgLin, sizeof(psdAvgLin));
        psdHistMs[slot].store(psdFrameMs, std::memory_order_relaxed);
        psdHistSeq[slot].store(n, std::memory_order_release);
        psdHistCount.store(n+1, std::memory_order_release);
    }
}

// Stereogram 3D (v1.81.66) : énergie par position stéréo, voir PluginProcessor.h
void MerlinHost::computeStereoFrame()
{
    for(int i=0;i<PSD_FFT_SIZE;++i){
        const int k=(psdRingWrite+i)%PSD_FFT_SIZE;
        stFFTL[i]=stRingL[k]; stFFTR[i]=stRingR[k];
    }
    std::fill(stFFTL+PSD_FFT_SIZE, stFFTL+2*PSD_FFT_SIZE, 0.f);
    std::fill(stFFTR+PSD_FFT_SIZE, stFFTR+2*PSD_FFT_SIZE, 0.f);
    psdWindowFn.multiplyWithWindowingTable(stFFTL, (size_t)PSD_FFT_SIZE);
    psdWindowFn.multiplyWithWindowingTable(stFFTR, (size_t)PSD_FFT_SIZE);
    psdFFT.performRealOnlyForwardTransform(stFFTL, true);
    psdFFT.performRealOnlyForwardTransform(stFFTR, true);

    static constexpr float NORM=2.f/((float)PSD_FFT_SIZE*0.5f), N2=NORM*NORM;   // même repère que la PSD
    float acc[STEREO_BINS] {};
    auto put=[&acc](float pos, float e){
        const float x=juce::jlimit(0.f, (float)(STEREO_BINS-1), (pos+1.5f)/3.f*(float)(STEREO_BINS-1));
        const int i=(int)x; const float f=x-(float)i;
        acc[i]+=e*(1.f-f);
        if(i+1<STEREO_BINS) acc[i+1]+=e*f;
    };
    const double sr=currentSampleRate>0.0 ? currentSampleRate : 48000.0;
    const int b0=juce::jmax(1, (int)std::ceil(20.0*PSD_FFT_SIZE/sr));
    const int b1=juce::jmin(PSD_NUM_BINS-2, (int)(20000.0*PSD_FFT_SIZE/sr));
    constexpr float quarter=juce::MathConstants<float>::pi*0.25f;
    for(int b=b0;b<=b1;++b){
        const float lr=stFFTL[2*b], li=stFFTL[2*b+1], rr=stFFTR[2*b], ri=stFFTR[2*b+1];
        const float pl=lr*lr+li*li, pr=rr*rr+ri*ri, e=(pl+pr)*N2;
        if(e<1e-14f) continue;
        const float mr=lr+rr, mi=li+ri, dr=lr-rr, di=li-ri;
        // angle Mid / Side : 0 au centre, pi/4 d'un seul côté, pi/2 en opposition de phase
        const float d=std::atan2(std::sqrt(dr*dr+di*di), std::sqrt(mr*mr+mi*mi))/quarter;
        const float disp=d<=1.f ? d : 1.f+(d-1.f)*0.5f;   // 100 % .. 150 % au-delà
        if(d>1.02f && std::abs(pl-pr)<0.02f*(pl+pr)){ put(-disp, e*0.5f); put(disp, e*0.5f); }   // opposition sans côté dominant
        else put(pl>=pr ? -disp : disp, e);                                                       // L à gauche (négatif)
    }
    // léger flou : une fréquence pure n'est pas une aiguille d'un seul point
    for(int pass=0; pass<2; ++pass){
        float tmp[STEREO_BINS];
        for(int i=0;i<STEREO_BINS;++i)
            tmp[i]=0.25f*acc[juce::jmax(0, i-1)]+0.5f*acc[i]+0.25f*acc[juce::jmin(STEREO_BINS-1, i+1)];
        std::memcpy(acc, tmp, sizeof(acc));
    }
    for(int i=0;i<STEREO_BINS;++i){
        const float a = acc[i] < stAvg[i]*0.0631f ? psdAlphaFast : psdAlpha;
        stAvg[i]+=(acc[i]-stAvg[i])*a;
    }
    const juce::int64 n=stHistCount.load(std::memory_order_relaxed);
    const int slot=(int)(n%PSD_HIST);
    stHistSeq[slot].store(-1, std::memory_order_release);
    std::memcpy(stHist[slot], stAvg, sizeof(stAvg));
    stHistMs[slot].store(psdFrameMs, std::memory_order_relaxed);
    stHistSeq[slot].store(n, std::memory_order_release);
    stHistCount.store(n+1, std::memory_order_release);
}

bool MerlinHost::getStereoAt(double timeMs, float* destDb) const
{
    if(destDb==nullptr) return false;
    const juce::int64 count=stHistCount.load(std::memory_order_acquire);
    if(count<2) return false;
    int a=-1, b=-1;
    for(juce::int64 k=count-1; k>=juce::jmax((juce::int64)0, count-PSD_HIST+2); --k){
        const int slot=(int)(k%PSD_HIST);
        if(stHistSeq[slot].load(std::memory_order_acquire)!=k) continue;
        if(stHistMs[slot].load(std::memory_order_relaxed)<=timeMs){ a=slot; break; }
        b=slot;
    }
    if(a<0 && b<0) return false;
    if(a<0) a=b;
    float w=0.f;
    if(b>=0 && b!=a){
        const double ta=stHistMs[a].load(std::memory_order_relaxed), tb=stHistMs[b].load(std::memory_order_relaxed);
        w=(float)juce::jlimit(0.0, 1.0, tb>ta ? (timeMs-ta)/(tb-ta) : 1.0);
    } else b=a;
    for(int i=0;i<STEREO_BINS;++i){
        const float p=stHist[a][i]+(stHist[b][i]-stHist[a][i])*w;
        destDb[i]=(p<1e-12f)?-120.f:10.f*std::log10(p);
    }
    return true;
}

bool MerlinHost::getPSDAt(double timeMs, float* destDb, int numBins) const
{
    if(!destDb||numBins<=0) return false;
    const int nb=juce::jmin(numBins,PSD_NUM_BINS);
    const juce::int64 count=psdHistCount.load(std::memory_order_acquire);
    if(count<2) return false;
    // trames de la plus récente à la plus ancienne : a = la plus récente <= timeMs, b = la suivante
    int a=-1, b=-1;
    for(juce::int64 k=count-1; k>=juce::jmax((juce::int64)0, count-PSD_HIST+2); --k){
        const int slot=(int)(k%PSD_HIST);
        if(psdHistSeq[slot].load(std::memory_order_acquire)!=k) continue;
        const double t=psdHistMs[slot].load(std::memory_order_relaxed);
        if(t<=timeMs){ a=slot; break; }
        b=slot;
    }
    if(a<0 && b<0) return false;
    if(a<0) a=b;   // instant plus ancien que l'historique : la plus vieille trame
    float w=0.f;
    if(b>=0 && b!=a){
        const double ta=psdHistMs[a].load(std::memory_order_relaxed), tb=psdHistMs[b].load(std::memory_order_relaxed);
        w=(float)juce::jlimit(0.0, 1.0, tb>ta ? (timeMs-ta)/(tb-ta) : 1.0);
    } else b=a;
    const juce::int64 seqA=psdHistSeq[a].load(std::memory_order_acquire), seqB=psdHistSeq[b].load(std::memory_order_acquire);
    for(int i=0;i<nb;++i){
        const float p=psdHist[a][i]+(psdHist[b][i]-psdHist[a][i])*w;
        destDb[i]=(p<1e-12f)?-120.f:10.f*std::log10(p);
    }
    // réécrites pendant la lecture (lecteur très en retard) : repli sur la dernière trame
    if(psdHistSeq[a].load(std::memory_order_acquire)!=seqA || psdHistSeq[b].load(std::memory_order_acquire)!=seqB)
        return getPSDData(destDb, numBins);
    return true;
}

bool MerlinHost::getPSDData(float* destDb,int numBins) const
{
    if(!destDb||numBins<=0) return false;
    const int n=juce::jmin(numBins,PSD_NUM_BINS);
    const int r=psdReadIdx.load(std::memory_order_acquire);
    for(int b=0;b<n;++b){
        const float p=psdBuf[r][b];
        destDb[b]=(p<1e-12f)?-120.f:10.f*std::log10(p);
    }
    return true;
}
// Module Atmos : enceinte → canal du bus. Les bus 5.1 nomment leurs surrounds
// Ls / Rs sans « side » ; les 5.1.2 / 7.1.2 n'ont qu'une paire de hauteurs
// (top side), placée sur Ltf / Rtf.
void MerlinHost::updateAtmosMap()
{
    using CS=juce::AudioChannelSet;
    const auto set=CS::stereo();
    const CS::ChannelType want[kAtmosCh][2]={
        { CS::left, CS::left }, { CS::right, CS::right }, { CS::centre, CS::centre }, { CS::LFE, CS::LFE },
        { CS::leftSurroundSide, CS::leftSurround }, { CS::rightSurroundSide, CS::rightSurround },
        { CS::leftSurroundRear, CS::leftSurroundRear }, { CS::rightSurroundRear, CS::rightSurroundRear },
        { CS::topFrontLeft, CS::topSideLeft }, { CS::topFrontRight, CS::topSideRight },
        { CS::topRearLeft, CS::topRearLeft }, { CS::topRearRight, CS::topRearRight } };
    int mask=0;
    for(int e=0;e<kAtmosCh;++e)
    {
        int idx=set.getChannelIndexForType(want[e][0]);
        if(idx<0) idx=set.getChannelIndexForType(want[e][1]);
        if(set==CS::mono() && e==0) idx=0;
        atmosIdx[e]=idx;
        if(idx>=0) mask|=1<<e;
        atmosPeakAcc[e].store(0.f); atmosMs[e].store(0.f);
    }
    atmosPresent=mask;
    atmosBusCh=set.size();
}

void MerlinHost::getAtmosData(AtmosData& d)
{
    auto toDb=[](float a){ return a>1.0e-6f ? 20.f*std::log10(a) : -120.f; };
    for(int e=0;e<kAtmosCh;++e)
    {
        d.peakDb[e]=toDb(atmosPeakAcc[e].exchange(0.f, std::memory_order_relaxed));
        d.rmsDb[e] =toDb(std::sqrt(juce::jmax(0.f, atmosMs[e].load(std::memory_order_relaxed))));
    }
    d.present=atmosPresent.load();
    d.busChannels=atmosBusCh.load();
    const auto set=juce::AudioChannelSet::stereo();
    {   // nom du format : lit . LFE . hauteurs (2.0, 5.1, 7.1.4…)
        using CS=juce::AudioChannelSet;
        int bed=0, lfe=0, top=0;
        for(auto t : set.getChannelTypes()){
            if(t==CS::LFE || t==CS::LFE2) ++lfe;
            else if(t==CS::topFrontLeft || t==CS::topFrontRight || t==CS::topFrontCentre || t==CS::topMiddle
                 || t==CS::topRearLeft || t==CS::topRearRight || t==CS::topRearCentre || t==CS::topSideLeft || t==CS::topSideRight) ++top;
            else ++bed;
        }
        d.layout=juce::String(bed)+"."+juce::String(lfe)+(top>0 ? "."+juce::String(top) : juce::String());
    }
}

bool MerlinHost::getVuData(VuData& out) const
{
    juce::SpinLock::ScopedTryLockType sl(vuLock);
    if(!sl.isLocked()) return false;
    out=vuExport; return true;
}
bool MerlinHost::getLoudnessData(LoudnessData& out) const
{
    juce::SpinLock::ScopedTryLockType sl(vuLock);
    if(!sl.isLocked()) return false;
    out=loudExport; return true;
}
juce::uint64 MerlinHost::getScopeData(float* outL,float* outR,int n) const
{
    // jamais d'image vide : lecture sans verrou des n derniers échantillons
    // publiés (l'audio écrit au plus un bloc pendant la copie, loin derrière)
    n=juce::jlimit(0, SCOPE_MAX_READ, n);
    const juce::uint64 total=scopeTotal.load(std::memory_order_acquire);
    int rd=(int)((total-(juce::uint64)n) & (juce::uint64)(SCOPE_SIZE-1));
    for(int i=0;i<n;++i){
        outL[i]=scopeBuf.L[rd]; outR[i]=scopeBuf.R[rd];
        rd=(rd+1) & (SCOPE_SIZE-1);
    }
    return total;
}
void MerlinHost::getVectorData(VectorPoint* out,int& count) const
{
    juce::SpinLock::ScopedTryLockType sl(vectorLock);
    if(!sl.isLocked()){count=0;return;}
    const int n=juce::jmin(vectorCount,VECTOR_EXPORT);
    int rd=(vectorWrite-n+VECTOR_SIZE)%VECTOR_SIZE;
    for(int i=0;i<n;++i){out[i]=vectorBuf[rd];rd=(rd+1)%VECTOR_SIZE;}
    count=n;
}
int MerlinHost::readNewVectorData(juce::uint64& cursor,VectorPoint* out,int maxCount) const
{
    juce::SpinLock::ScopedTryLockType sl(vectorLock);
    if(!sl.isLocked()) return 0;
    const juce::uint64 total=vectorTotal;
    if(cursor>total) cursor=total;   // flux redémarré
    const int n=(int)juce::jmin<juce::uint64>(total-cursor, (juce::uint64)juce::jmin(maxCount, vectorCount));
    int rd=(vectorWrite-n+VECTOR_SIZE)%VECTOR_SIZE;
    for(int i=0;i<n;++i){ out[i]=vectorBuf[rd]; rd=(rd+1)%VECTOR_SIZE; }
    cursor=total;
    return n;
}
void MerlinHost::getMultibandVectorData(int band,VectorPoint* out,int& count) const
{
    band=juce::jlimit(0,2,band);
    juce::SpinLock::ScopedTryLockType sl(mbVectorLock);
    if(!sl.isLocked()){count=0;return;}
    const int n=juce::jmin(mbVectorCount[band],MB_VECTOR_EXPORT);
    int rd=(mbVectorWrite[band]-n+MB_VECTOR_SIZE)%MB_VECTOR_SIZE;
    for(int i=0;i<n;++i){out[i]=mbVectorBuf[band][rd];rd=(rd+1)%MB_VECTOR_SIZE;}
    count=n;
}


//==============================================================================
// Axone : le signal analyse arrive par blocs (memes donnees que l'oscilloscope)
void MerlinHost::process (const float* L, const float* R, int n)
{
    if (n <= 0 || ! wanted.load (std::memory_order_relaxed)) return;
    if (scratch.getNumSamples() < n) scratch.setSize (2, n, false, false, true);
    scratch.copyFrom (0, 0, L, n);
    scratch.copyFrom (1, 0, R != nullptr ? R : L, n);
    juce::AudioBuffer<float> view (scratch.getArrayOfWritePointers(), 2, n);
    juce::MidiBuffer none;
    processBlock (view, none);
}
