#include "HeartDsp.h"
#include <algorithm>
#include <cmath>
#include <cstring>
namespace heart { namespace { constexpr double pi=3.14159265358979323846; }
namespace {
std::uint16_t readLe16(const std::uint8_t* p) noexcept {
 return static_cast<std::uint16_t>(p[0] | (static_cast<std::uint16_t>(p[1]) << 8U));
}
std::uint32_t readLe32(const std::uint8_t* p) noexcept {
 return static_cast<std::uint32_t>(p[0]) | (static_cast<std::uint32_t>(p[1]) << 8U) |
        (static_cast<std::uint32_t>(p[2]) << 16U) | (static_cast<std::uint32_t>(p[3]) << 24U);
}
}
bool WaveDecoder::open(const std::uint8_t* bytes, std::size_t size) noexcept {
 close();
 if (!bytes || size < 12 || std::memcmp(bytes, "RIFF", 4) != 0 ||
     std::memcmp(bytes + 8, "WAVE", 4) != 0) return false;
 const std::uint64_t riffEnd64 = static_cast<std::uint64_t>(readLe32(bytes + 4)) + 8ULL;
 if (riffEnd64 > size || riffEnd64 < 12) return false;
 const std::size_t riffEnd = static_cast<std::size_t>(riffEnd64);
 bool haveFmt = false, haveData = false;
 std::uint16_t tag = 0, channels = 0, bits = 0, align = 0;
 std::uint32_t sampleRate = 0;
 std::size_t dataOffset = 0, dataSize = 0;
 for (std::size_t offset = 12; offset + 8 <= riffEnd;) {
  const std::uint32_t chunkSize32 = readLe32(bytes + offset + 4);
  const std::size_t chunkSize = static_cast<std::size_t>(chunkSize32);
  const std::size_t payload = offset + 8;
  if (chunkSize > riffEnd - payload) return false;
  if (std::memcmp(bytes + offset, "fmt ", 4) == 0) {
   if (chunkSize < 16) return false;
   tag = readLe16(bytes + payload); channels = readLe16(bytes + payload + 2);
   sampleRate = readLe32(bytes + payload + 4); align = readLe16(bytes + payload + 12);
   bits = readLe16(bytes + payload + 14); haveFmt = true;
  } else if (std::memcmp(bytes + offset, "data", 4) == 0 && !haveData) {
   dataOffset = payload; dataSize = chunkSize; haveData = true;
  }
  const std::size_t padded = chunkSize + (chunkSize & 1U);
  if (padded > riffEnd - payload) return false;
  offset = payload + padded;
 }
 if (!haveFmt || !haveData || (channels != 1 && channels != 2) || sampleRate < 8000 || sampleRate > 384000) return false;
 if (tag != 1 && tag != 3) return false;
 if ((tag == 1 && bits != 8 && bits != 16 && bits != 24 && bits != 32) || (tag == 3 && bits != 32)) return false;
 const std::uint32_t expectedAlign = static_cast<std::uint32_t>(channels) * (bits / 8U);
 if (align != expectedAlign || align == 0 || dataSize % align != 0) return false;
 bytes_ = bytes; size_ = size; dataOffset_ = dataOffset; dataBytes_ = dataSize;
 formatTag_ = tag; blockAlign_ = align; position_ = 0;
 info_ = {sampleRate, channels, bits, static_cast<std::uint64_t>(dataSize / align)};
 return true;
}
bool WaveDecoder::seekFrame(std::uint64_t frame) noexcept {
 if (!bytes_ || frame > info_.totalFrames) return false;
 position_ = frame;
 return true;
}

std::size_t WaveDecoder::readFrames(float* output, std::size_t capacityFrames) noexcept {
 if (!bytes_ || !output || capacityFrames == 0) return 0;
 const std::uint64_t remaining = info_.totalFrames - position_;
 const std::size_t count = static_cast<std::size_t>(std::min<std::uint64_t>(remaining, capacityFrames));
 const std::size_t bytesPerSample = info_.bitsPerSample / 8U;
 const auto decode = [&](const std::uint8_t* p) noexcept -> float {
  if (formatTag_ == 3) {
   float value{}; std::uint32_t raw = readLe32(p); std::memcpy(&value, &raw, sizeof(value));
   return std::isfinite(value) ? std::clamp(value, -1.0F, 1.0F) : 0.0F;
  }
  switch (info_.bitsPerSample) {
   case 8: return (static_cast<float>(p[0]) - 128.0F) / 128.0F;
   case 16: return static_cast<float>(static_cast<std::int16_t>(readLe16(p))) / 32768.0F;
   case 24: {
    std::int32_t v = static_cast<std::int32_t>(p[0]) | (static_cast<std::int32_t>(p[1]) << 8) | (static_cast<std::int32_t>(p[2]) << 16);
    if ((v & 0x800000) != 0) v |= static_cast<std::int32_t>(0xFF000000U);
    return static_cast<float>(v) / 8388608.0F;
   }
   case 32: return static_cast<float>(static_cast<std::int32_t>(readLe32(p))) / 2147483648.0F;
   default: return 0.0F;
  }
 };
 for (std::size_t frame = 0; frame < count; ++frame) {
  const std::uint8_t* source = bytes_ + dataOffset_ + static_cast<std::size_t>(position_ + frame) * blockAlign_;
  const float left = decode(source);
  const float right = info_.channels == 2 ? decode(source + bytesPerSample) : left;
  output[frame * 2] = left; output[frame * 2 + 1] = right;
 }
 position_ += count;
 return count;
}

void PlaybackRate::buildKernel() noexcept {
 constexpr double piLocal = 3.14159265358979323846;
 const double cutoff = 0.475 / std::max(1.0, static_cast<double>(rate_));
 for (std::size_t phase = 0; phase < kPhases; ++phase) {
  const double fraction = static_cast<double>(phase) / static_cast<double>(kPhases);
  double sum = 0.0;
  for (std::size_t tap = 0; tap < kTaps; ++tap) {
   const double offset = static_cast<double>(static_cast<int>(tap) - 7) - fraction;
   const double x = 2.0 * cutoff * offset;
   const double sinc = std::abs(x) < 1.0e-12 ? 1.0 : std::sin(piLocal * x) / (piLocal * x);
   const double window = 0.42 - 0.5 * std::cos(2.0 * piLocal * static_cast<double>(tap) / 15.0)
                               + 0.08 * std::cos(4.0 * piLocal * static_cast<double>(tap) / 15.0);
   const double coefficient = 2.0 * cutoff * sinc * window;
   coefficients_[phase][tap] = static_cast<float>(coefficient);
   sum += coefficient;
  }
  if (std::abs(sum) > 1.0e-12) {
   for (auto& coefficient : coefficients_[phase]) coefficient = static_cast<float>(coefficient / sum);
  }
 }
}
bool PlaybackRate::setRate(float rate) noexcept {
 if (!std::isfinite(rate) || rate < 0.5F || rate > 2.0F) return false;
 rate_ = rate;
 buildKernel();
 return true;
}
std::size_t PlaybackRate::process(const float* input, std::size_t inputFrames,
                                  float* output, std::size_t outputCapacity,
                                  std::size_t& consumedFrames) noexcept {
 consumedFrames = 0;
 if (!input || !output || inputFrames <= kHistory || outputCapacity == 0) return 0;
 std::size_t produced = 0;
 while (produced < outputCapacity && phase_ + 8.0 < static_cast<double>(inputFrames)) {
  const auto index = static_cast<std::size_t>(phase_);
  const auto phaseIndex = std::min<std::size_t>(kPhases - 1,
      static_cast<std::size_t>((phase_ - static_cast<double>(index)) * static_cast<double>(kPhases)));
  const auto& kernel = coefficients_[phaseIndex];
  const std::size_t out = produced * 2;
  for (std::size_t channel = 0; channel < 2; ++channel) {
   double value = 0.0;
   for (std::size_t tap = 0; tap < kTaps; ++tap) {
    const auto sourceIndex = static_cast<std::int64_t>(index) + static_cast<std::int64_t>(tap) - 7;
    float sample = 0.0F;
    if (sourceIndex < 0) {
     const auto back = static_cast<std::size_t>(-sourceIndex);
     if (back <= historyCount_) {
      const auto slot = (historyWrite_ + kHistory - back) % kHistory;
      sample = history_[slot][channel];
     } else {
      sample = input[channel];
     }
    } else {
     sample = input[static_cast<std::size_t>(sourceIndex) * 2 + channel];
    }
    if (!std::isfinite(sample)) sample = 0.0F;
    value += static_cast<double>(sample) * kernel[tap];
   }
   output[out + channel] = std::isfinite(value) ? static_cast<float>(value) : 0.0F;
  }
  ++produced;
  phase_ += static_cast<double>(rate_);
 }
 const auto whole = static_cast<std::size_t>(phase_);
 consumedFrames = std::min(whole, inputFrames);
 for (std::size_t frame = 0; frame < consumedFrames; ++frame) {
  const float left = std::isfinite(input[frame * 2]) ? input[frame * 2] : 0.0F;
  const float right = std::isfinite(input[frame * 2 + 1]) ? input[frame * 2 + 1] : 0.0F;
  history_[historyWrite_] = {left, right};
  historyWrite_ = (historyWrite_ + 1) % kHistory;
  historyCount_ = std::min(kHistory, historyCount_ + 1);
 }
 phase_ -= static_cast<double>(consumedFrames);
 return produced;
}
Engine::Engine(){ constexpr std::array<float,kEqBands> f{31,63,125,250,500,1000,2000,4000,8000,16000}; for(std::size_t i=0;i<kEqBands;++i) controlBands_[i]={f[i],0,1,false}; (void)configure(controlSettings_); }
float Engine::dbToGain(float d) noexcept{return std::pow(10.0F,std::clamp(d,-60.0F,24.0F)/20.0F);} float Engine::finiteOrZero(float x) noexcept{return std::isfinite(x)?x:0.0F;}
bool Engine::validSettings(const Settings&s) noexcept{return std::isfinite(s.sampleRate)&&s.sampleRate>=8000&&s.sampleRate<=384000&&std::isfinite(s.preampDb)&&std::isfinite(s.outputCeilingDb)&&std::isfinite(s.limiterReleaseMs)&&std::isfinite(s.lookaheadMs);}
bool Engine::validBand(const EqBand&b) noexcept{return std::isfinite(b.frequencyHz)&&std::isfinite(b.gainDb)&&std::isfinite(b.q)&&b.frequencyHz>0&&b.q>0;}
Engine::Coeff Engine::makePeaking(double sr,double freq,double q,double db) noexcept{double f=std::clamp(freq,10.0,sr*.45),A=std::pow(10.0,db/40.0),w=2*pi*f/sr,alpha=std::sin(w)/(2*q),cw=std::cos(w),a0=1+alpha/A;return{(1+alpha*A)/a0,(-2*cw)/a0,(1-alpha*A)/a0,(-2*cw)/a0,(1-alpha/A)/a0};}
bool Engine::configure(const Settings&s) noexcept{if(!validSettings(s))return false;controlSettings_=s;controlSettings_.preampDb=std::clamp(s.preampDb,-24.0F,12.0F);controlSettings_.outputCeilingDb=std::clamp(s.outputCeilingDb,-12.0F,0.0F);controlSettings_.limiterReleaseMs=std::clamp(s.limiterReleaseMs,10.0F,1000.0F);controlSettings_.lookaheadMs=std::clamp(s.lookaheadMs,0.0F,10.0F);lookaheadFrames_=std::min<std::size_t>(kDelayCapacity-1,static_cast<std::size_t>(std::llround(controlSettings_.lookaheadMs*0.001*controlSettings_.sampleRate)));controlLookaheadFrames_=lookaheadFrames_;reportedLatencyFrames_.store(static_cast<std::uint32_t>(lookaheadFrames_),std::memory_order_relaxed);activeSettings_=controlSettings_;preampGain_=dbToGain(controlSettings_.preampDb);ceilingGain_=dbToGain(controlSettings_.outputCeilingDb);double sec=controlSettings_.limiterReleaseMs/1000.0;limiterReleaseCoefficient_=static_cast<float>(std::exp(-1.0/(sec*controlSettings_.sampleRate)));for(std::size_t i=0;i<kEqBands;++i){auto&b=controlBands_[i];filters_[i].set(makePeaking(activeSettings_.sampleRate,b.frequencyHz,b.q,b.enabled?b.gainDb:0),b.enabled&&std::abs(b.gainDb)>=0.001F);}read_.store(0,std::memory_order_relaxed);write_.store(0,std::memory_order_relaxed);reset();return true;}
bool Engine::setBand(std::size_t i,const EqBand&b) noexcept{if(i>=kEqBands||!validBand(b))return false;controlBands_[i]=b;controlBands_[i].gainDb=std::clamp(b.gainDb,-24.0F,12.0F);controlBands_[i].q=std::clamp(b.q,.1F,10.0F);filters_[i].set(makePeaking(activeSettings_.sampleRate,controlBands_[i].frequencyHz,controlBands_[i].q,controlBands_[i].enabled?controlBands_[i].gainDb:0),controlBands_[i].enabled&&std::abs(controlBands_[i].gainDb)>=0.001F);filters_[i].clear();return true;}
bool Engine::enqueue(const Command&c) noexcept{auto w=write_.load(std::memory_order_relaxed),n=(w+1)%kCommandQueueCapacity;if(n==read_.load(std::memory_order_acquire))return false;queue_[w]=c;write_.store(n,std::memory_order_release);return true;}
bool Engine::dequeue(Command&c) noexcept{auto r=read_.load(std::memory_order_relaxed);if(r==write_.load(std::memory_order_acquire))return false;c=queue_[r];read_.store((r+1)%kCommandQueueCapacity,std::memory_order_release);return true;}
bool Engine::postSettings(const Settings&s) noexcept{if(!validSettings(s)||s.sampleRate!=controlSettings_.sampleRate)return false;Settings n=s;n.preampDb=std::clamp(s.preampDb,-24.0F,12.0F);n.outputCeilingDb=std::clamp(s.outputCeilingDb,-12.0F,0.0F);n.limiterReleaseMs=std::clamp(s.limiterReleaseMs,10.0F,1000.0F);n.lookaheadMs=std::clamp(s.lookaheadMs,0.0F,10.0F);const auto requestedLookahead=std::min<std::size_t>(kDelayCapacity-1,static_cast<std::size_t>(std::llround(n.lookaheadMs*0.001*n.sampleRate)));if(requestedLookahead!=controlLookaheadFrames_)return false;Command c;c.type=Type::Settings;c.settings=n;c.gain=dbToGain(n.preampDb);c.ceiling=dbToGain(n.outputCeilingDb);c.release=static_cast<float>(std::exp(-1.0/((n.limiterReleaseMs/1000.0)*n.sampleRate)));c.index=static_cast<std::uint32_t>(std::min<std::size_t>(kDelayCapacity-1,static_cast<std::size_t>(std::llround(n.lookaheadMs*0.001*n.sampleRate))));if(!enqueue(c))return false;controlSettings_=n;return true;}
bool Engine::postBand(std::size_t i,const EqBand&b) noexcept{if(i>=kEqBands||!validBand(b))return false;EqBand n=b;n.gainDb=std::clamp(n.gainDb,-24.0F,12.0F);n.q=std::clamp(n.q,.1F,10.0F);Command c;c.type=Type::Band;c.index=static_cast<std::uint32_t>(i);c.coeff=makePeaking(controlSettings_.sampleRate,n.frequencyHz,n.q,n.enabled?n.gainDb:0);c.enabled=n.enabled&&std::abs(n.gainDb)>=0.001F;if(!enqueue(c))return false;controlBands_[i]=n;return true;}
bool Engine::postDirectMode(bool b) noexcept{Command c;c.type=Type::Direct;c.enabled=b;if(!enqueue(c))return false;controlSettings_.directMode=b;return true;}
bool Engine::postLimiterEnabled(bool b) noexcept{Command c;c.type=Type::Limiter;c.enabled=b;if(!enqueue(c))return false;controlSettings_.limiterEnabled=b;return true;}
void Engine::Biquad::clear() noexcept {
 z1L=z2L=z1R=z2R=oldZ1L=oldZ2L=oldZ1R=oldZ2R=0;
 fadeRemaining=0; oldActive=false;
}
void Engine::Biquad::set(const Coeff& x,bool on) noexcept {
 // Preserve the previous filter and its delay state for a short output crossfade.
 oldC=c; oldActive=active;
 oldZ1L=z1L; oldZ2L=z2L; oldZ1R=z1R; oldZ2R=z2R;
 c=x; active=on; fadeRemaining=128U;
 if(!oldActive){ z1L=z2L=z1R=z2R=0; }
}
float Engine::Biquad::process(float x,bool right) noexcept {
 double& z1=right?z1R:z1L; double& z2=right?z2R:z2L;
 double yNew=active?(c.b0*x+z1):x;
 if(active){ z1=c.b1*x-c.a1*yNew+z2; z2=c.b2*x-c.a2*yNew; }
 if(!std::isfinite(yNew)||!std::isfinite(z1)||!std::isfinite(z2)){ z1=z2=0; yNew=0; }
 double y=yNew;
 if(fadeRemaining>0){
  double yOld=x;
  if(oldActive){
   double& oz1=right?oldZ1R:oldZ1L; double& oz2=right?oldZ2R:oldZ2L;
   yOld=oldC.b0*x+oz1;
   oz1=oldC.b1*x-oldC.a1*yOld+oz2; oz2=oldC.b2*x-oldC.a2*yOld;
   if(!std::isfinite(yOld)||!std::isfinite(oz1)||!std::isfinite(oz2)){ oz1=oz2=0; yOld=0; }
  }
  const double progressed=double(129U-fadeRemaining)/128.0;
  y=yOld+(yNew-yOld)*progressed;
  // Decrement once per stereo frame, after both channels have used the same blend.
  if(right && --fadeRemaining==0) oldActive=false;
 }
 return static_cast<float>(y);
}
void Engine::apply(const Command&c) noexcept{switch(c.type){case Type::Settings:activeSettings_=c.settings;preampGain_=c.gain;ceilingGain_=c.ceiling;limiterReleaseCoefficient_=c.release;lookaheadFrames_=c.index;reportedLatencyFrames_.store(c.index,std::memory_order_relaxed);break;case Type::Band:if(c.index<kEqBands)filters_[c.index].set(c.coeff,c.enabled);break;case Type::Direct:
  if(activeSettings_.directMode && !c.enabled){
   // Do not replay samples buffered before/while exact bypass was active.
   frameIndex_=peakHead_=peakTail_=0;
   limiterGain_=1.0F;
  }
  activeSettings_.directMode=c.enabled;
  break;case Type::Limiter:activeSettings_.limiterEnabled=c.enabled;break;}}
void Engine::drain() noexcept{Command c;for(unsigned i=0;i<16&&dequeue(c);++i)apply(c);}
void Engine::reset() noexcept{limiterGain_=1;frameIndex_=peakHead_=peakTail_=0;delayL_.fill(0);delayR_.fill(0);inPeak_=0;outPeak_=0;inRms_=0;outRms_=0;clipped_=0;for(auto&f:filters_)f.clear();}
Metering Engine::metering()const noexcept{return{inPeak_.load(std::memory_order_relaxed),outPeak_.load(std::memory_order_relaxed),inRms_.load(std::memory_order_relaxed),outRms_.load(std::memory_order_relaxed),clipped_.load(std::memory_order_relaxed)};}
void Engine::process(float*s,std::size_t frames) noexcept{
 if(!s||!frames) return;
 drain();
 if(activeSettings_.directMode) return;
 double is=0,os=0;float ip=0,op=0;std::uint64_t clip=0;
 for(std::size_t f=0;f<frames;++f){
  const std::size_t i=f*2;float l=finiteOrZero(s[i]),r=finiteOrZero(s[i+1]);
  ip=std::max(ip,std::max(std::abs(l),std::abs(r)));is+=double(l)*l+double(r)*r;
  l*=preampGain_;r*=preampGain_;
  for(auto&b:filters_)if(b.active||b.fadeRemaining>0){l=b.process(l,false);r=b.process(r,true);}
  const float peak=std::max(std::abs(l),std::abs(r));
  const std::uint64_t seq=frameIndex_++;
  const std::size_t slot=static_cast<std::size_t>(seq%kDelayCapacity);delayL_[slot]=l;delayR_[slot]=r;
  while(peakTail_>peakHead_&&peakValues_[static_cast<std::size_t>((peakTail_-1)%kPeakDequeCapacity)]<=peak)--peakTail_;
  peakIndices_[static_cast<std::size_t>(peakTail_%kPeakDequeCapacity)]=seq;peakValues_[static_cast<std::size_t>(peakTail_%kPeakDequeCapacity)]=peak;++peakTail_;
  const std::uint64_t windowStart=seq>lookaheadFrames_?seq-lookaheadFrames_:0;
  while(peakTail_>peakHead_&&peakIndices_[static_cast<std::size_t>(peakHead_%kPeakDequeCapacity)]<windowStart)++peakHead_;
  float outL=0,outR=0;
  if(seq>=lookaheadFrames_){
   const std::uint64_t delayed=seq-lookaheadFrames_;const std::size_t delayedSlot=static_cast<std::size_t>(delayed%kDelayCapacity);
   float gain=1.0F;
   if(activeSettings_.limiterEnabled){const float windowPeak=peakTail_>peakHead_?peakValues_[static_cast<std::size_t>(peakHead_%kPeakDequeCapacity)]:0.0F;const float target=windowPeak>ceilingGain_&&windowPeak>0?ceilingGain_/windowPeak:1.0F;if(target<limiterGain_)limiterGain_=target;else limiterGain_=1.0F-(1.0F-limiterGain_)*limiterReleaseCoefficient_;gain=limiterGain_;}
   else limiterGain_=1.0F;
   outL=delayL_[delayedSlot]*gain;outR=delayR_[delayedSlot]*gain;
  }
  if(std::abs(outL)>1||std::abs(outR)>1)++clip;
  outL=std::clamp(finiteOrZero(outL),-1.0F,1.0F);outR=std::clamp(finiteOrZero(outR),-1.0F,1.0F);
  s[i]=outL;s[i+1]=outR;op=std::max(op,std::max(std::abs(outL),std::abs(outR)));os+=double(outL)*outL+double(outR)*outR;
 }
 const double count=double(frames)*2;inPeak_=ip;outPeak_=op;inRms_=static_cast<float>(std::sqrt(is/count));outRms_=static_cast<float>(std::sqrt(os/count));clipped_.fetch_add(clip,std::memory_order_relaxed);
}
}
