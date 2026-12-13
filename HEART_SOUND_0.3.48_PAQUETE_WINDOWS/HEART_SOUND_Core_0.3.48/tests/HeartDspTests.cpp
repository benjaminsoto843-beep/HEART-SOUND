#include "HeartDsp.h"
#include "HeartPlayer.h"
#include "HeartLibrary.h"
#include "HeartAudioBuffer.h"
#include "HeartSampleRateConverter.h"
#include <filesystem>
#include <fstream>
#include <array>
#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdlib>
#include <iostream>
#include <limits>
#include <thread>
#include <vector>
#include <cstdint>
namespace {
void require(bool ok,const char*m){if(!ok){std::cerr<<"FALLO: "<<m<<'\n';std::exit(1);}}
void put16(std::vector<std::uint8_t>& b,std::uint16_t v){b.push_back(static_cast<std::uint8_t>(v));b.push_back(static_cast<std::uint8_t>(v>>8U));}
void put32(std::vector<std::uint8_t>& b,std::uint32_t v){for(unsigned i=0;i<4;++i)b.push_back(static_cast<std::uint8_t>(v>>(8U*i)));}
std::vector<std::uint8_t> makeWave16(){
 std::vector<std::uint8_t>b; b.insert(b.end(),{'R','I','F','F'}); put32(b,40); b.insert(b.end(),{'W','A','V','E','f','m','t',' '}); put32(b,16); put16(b,1); put16(b,2); put32(b,48000); put32(b,192000); put16(b,4); put16(b,16); b.insert(b.end(),{'d','a','t','a'}); put32(b,4); put16(b,0x4000); put16(b,0xC000); return b;
}
}
int main(){
 // Preallocated SPSC stereo ring buffer: partial writes, wraparound, empty/full and concurrent transfer.
 heart::AudioRingBuffer invalidBuffer(100);
 require(!invalidBuffer.valid(), "rechaza capacidad que no es potencia de dos");
 heart::AudioRingBuffer ring(8);
 require(ring.valid() && ring.capacityFrames()==8, "crea buffer estéreo de capacidad fija");
 std::array<float,20> ringIn{}; for(std::size_t i=0;i<10;++i){ringIn[2*i]=static_cast<float>(i);ringIn[2*i+1]=-static_cast<float>(i);}
 require(ring.push(ringIn.data(),6)==6, "escribe frames disponibles");
 require(ring.push(ringIn.data()+12,4)==2, "limita escritura cuando se llena");
 require(ring.readableFrames()==8 && ring.writableFrames()==0, "informa estado lleno");
 std::array<float,20> ringOut{};
 require(ring.pop(ringOut.data(),5)==5, "lee una parte del buffer");
 require(ring.push(ringIn.data()+16,2)==2, "escribe tras liberar espacio y cruza el final");
 require(ring.pop(ringOut.data()+10,5)==5, "lee frames restantes tras wraparound");
 for(std::size_t i=0;i<10;++i) require(ringOut[2*i]==static_cast<float>(i) && ringOut[2*i+1]==-static_cast<float>(i), "mantiene orden y canales al cruzar el buffer");
 require(ring.pop(ringOut.data(),1)==0, "lectura vacía devuelve cero");
 ring.reset(); require(ring.readableFrames()==0 && ring.writableFrames()==8, "reinicia con stream detenido");
 heart::AudioRingBuffer concurrentRing(1024);
 constexpr std::uint32_t transferFrames=100000;
 std::atomic<bool> transferOk{true};
 std::thread ringProducer([&]{std::array<float,128> block{};std::uint32_t sent=0;while(sent<transferFrames){auto n=std::min<std::uint32_t>(64,transferFrames-sent);for(std::uint32_t i=0;i<n;++i){block[2*i]=static_cast<float>(sent+i);block[2*i+1]=-static_cast<float>(sent+i);}auto pushed=concurrentRing.push(block.data(),n);sent+=static_cast<std::uint32_t>(pushed);if(pushed==0)std::this_thread::yield();}});
 std::thread ringConsumer([&]{std::array<float,96> block{};std::uint32_t received=0;while(received<transferFrames){auto n=concurrentRing.pop(block.data(),48);if(n==0){std::this_thread::yield();continue;}for(std::size_t i=0;i<n;++i){const float expected=static_cast<float>(received+i);if(block[2*i]!=expected||block[2*i+1]!=-expected)transferOk.store(false,std::memory_order_relaxed);}received+=static_cast<std::uint32_t>(n);}});
 ringProducer.join(); ringConsumer.join(); require(transferOk.load(), "transferencia SPSC concurrente conserva datos y orden");
 // Library indexing: supported extensions, recursive scan, duplicate avoidance and codec probing.
 const auto libRoot = std::filesystem::temp_directory_path() / "heart_sound_library_test";
 std::error_code fsError; std::filesystem::remove_all(libRoot, fsError);
 std::filesystem::create_directories(libRoot / "nested", fsError);
 require(!fsError, "crea carpeta temporal de biblioteca");
 { std::ofstream f(libRoot / "Alpha.WAV", std::ios::binary); f << "RIFF"; }
 { std::ofstream f(libRoot / "nested" / "Beta.mp3", std::ios::binary); f << "ID3"; }
 { std::ofstream f(libRoot / "nested" / "Gamma.flac", std::ios::binary); f << "fLaC"; }
 { std::ofstream f(libRoot / "ignore.txt"); f << "x"; }
 heart::MusicLibrary library; auto scan = library.scanDirectory(libRoot, true);
 require(scan.added == 3 && library.size() == 3, "indexa formatos de audio reconocidos");
 std::size_t wavReady = 0, indexedOnly = 0;
 for (const auto& item : library.tracks()) {
  if (item.decoderAvailable) wavReady++; else indexedOnly++;
  if (item.format == heart::AudioFormat::Mp3 || item.format == heart::AudioFormat::Flac)
   require(!item.decoderAvailable, "no anuncia archivos MP3/FLAC falsos como reproducibles");
 }
 require(wavReady == 1 && indexedOnly == 2, "distingue WAV reproducible de MP3/FLAC solo indexados");
 auto scanAgain = library.scanDirectory(libRoot, true);
 require(scanAgain.added == 0 && library.size() == 3, "evita duplicar archivos al volver a escanear");
 require(library.at(0) != nullptr && library.find(library.at(0)->id) != nullptr, "consulta pistas por índice e ID");
 require(library.at(99) == nullptr && library.find(0) == nullptr, "rechaza consultas fuera de rango");
 auto byTitle = library.search("alpha");
 require(byTitle.size() == 1 && byTitle[0]->title == "Alpha", "busca por título sin distinguir mayúsculas");
 auto byFormat = library.search(".mp3");
 require(byFormat.size() == 1 && byFormat[0]->format == heart::AudioFormat::Mp3, "busca por extensión");
 require(library.search("").size() == 3, "búsqueda vacía devuelve toda la biblioteca");
 std::filesystem::remove(libRoot / "nested" / "Beta.mp3", fsError);
 require(library.removeMissingFiles() == 1 && library.size() == 2, "limpia entradas cuyos archivos desaparecieron");
 heart::MusicLibrary invalidLibrary; auto invalidScan = invalidLibrary.scanDirectory(libRoot / "missing");
 require(invalidScan.errors == 1 && invalidLibrary.size() == 0, "informa carpeta inexistente sin bloquear");
 std::filesystem::remove_all(libRoot, fsError);
 // Fixed-capacity player queue: navigation, repeat, shuffle and removal.
 heart::PlayerQueue queue; const std::array<std::uint32_t,4> ids{10,20,30,40};
 require(queue.load(ids.data(),ids.size()),"carga playlist");
 std::uint32_t track=0; require(queue.next(track)&&track==10,"inicia playlist");
 require(queue.next(track)&&track==20,"avanza playlist");
 require(queue.previous(track)&&track==10,"retrocede playlist");
 require(!queue.previous(track),"no retrocede antes del inicio sin repeat");
 queue.setRepeat(heart::RepeatMode::One); require(queue.next(track)&&track==10,"repeat one mantiene pista");
 queue.setRepeat(heart::RepeatMode::All); require(queue.select(3)&&queue.next(track)&&track==10,"repeat all vuelve al inicio");
 require(queue.select(3),"selecciona pista antes de shuffle");
 require(queue.current(track) && track==40,"confirma pista seleccionada antes de shuffle");
 require(queue.setShuffle(true,12345U),"activa shuffle");
 require(queue.current(track) && track==40,"shuffle conserva la pista actual");
 require(queue.setShuffle(false),"desactiva shuffle");
 require(queue.current(track) && track==40,"desactivar shuffle conserva pista actual");
 require(queue.setShuffle(true,12345U),"reactiva shuffle para recorrer la lista");
 std::array<std::uint32_t,4> shuffled{}; require(queue.current(shuffled[0]),"mantiene selección al reactivar shuffle");
 for(std::size_t i=1;i<shuffled.size();++i){require(queue.next(track),"recorre playlist aleatoria");shuffled[i]=track;}
 auto sorted=shuffled; std::sort(sorted.begin(),sorted.end()); require(sorted==ids,"shuffle conserva todas las pistas");
 require(queue.setShuffle(false),"desactiva shuffle tras recorrer lista");
 require(queue.select(3)&&queue.remove(0),"elimina pista");
 require(queue.current(track)&&track==40,"mantiene pista actual al eliminar una anterior");
 require(queue.size()==3,"actualiza cantidad de pistas");
 heart::PlayerQueue duplicates; const std::array<std::uint32_t,4> repeated{7,9,7,11};
 require(duplicates.load(repeated.data(),repeated.size()),"carga IDs repetidos");
 require(duplicates.remove(2),"elimina segunda aparición de ID repetido");
 require(duplicates.setShuffle(false),"restaura orden de IDs repetidos");
 require(duplicates.select(1)&&duplicates.current(track)&&track==9,"conserva orden correcto con IDs repetidos");
 // WAV decoder parses bounded RIFF chunks and converts stereo PCM16 to float.
 auto wavBytes=makeWave16(); heart::WaveDecoder wav;
 require(wav.open(wavBytes.data(),wavBytes.size()),"abre WAV PCM16 valido");
 require(wav.info().sampleRate==48000 && wav.info().channels==2 && wav.info().totalFrames==1,"lee metadata WAV");
 std::array<float,4> decoded{}; require(wav.readFrames(decoded.data(),2)==1,"decodifica frame WAV");
 require(std::abs(decoded[0]-.5F)<1e-6F && std::abs(decoded[1]+.5F)<1e-6F,"convierte PCM16 a float estéreo");
 require(wav.readFrames(decoded.data(),2)==0,"fin de archivo WAV correcto");
 require(std::abs(wav.durationSeconds()-(1.0/48000.0))<1e-12,"calcula duración WAV");
 require(wav.seekFrame(0),"permite volver al inicio");
 require(wav.readFrames(decoded.data(),1)==1,"reproduce después de rebobinar");
 require(!wav.seekFrame(2),"rechaza búsqueda fuera del archivo");
 heart::WaveDecoder badWav; require(!badWav.open(wavBytes.data(),wavBytes.size()-1),"rechaza WAV truncado");
 std::array<std::uint8_t,12> notWave{}; require(!badWav.open(notWave.data(),notWave.size()),"rechaza cabecera no WAV");
 // Sample-rate conversion keeps musical pitch while adapting the frame rate.
 heart::SampleRateConverter rateConvert;
 require(rateConvert.configure(44100,48000),"configura conversion 44.1 a 48 kHz");
 require(rateConvert.inputRate()==44100 && rateConvert.outputRate()==48000,"expone frecuencias de entrada y salida");
 std::array<float,8192> rateSource{}; std::array<float,16384> rateConverted{};
 constexpr std::size_t rateInputFrames=4096;
 for(std::size_t i=0;i<rateInputFrames;++i){float v=.25F*std::sin(2.0F*3.14159265F*1000.0F*static_cast<float>(i)/44100.0F);rateSource[2*i]=v;rateSource[2*i+1]=v;}
 std::size_t rateConsumed=0;
 const auto rateProduced=rateConvert.process(rateSource.data(),rateInputFrames,rateConverted.data(),8192,rateConsumed);
 require(rateProduced>4400 && rateProduced<4500,"convierte el número de frames a 48 kHz");
 require(rateConsumed>4000 && rateConsumed<=rateInputFrames,"informa consumo de entrada en conversión de frecuencia");
 double rateEnergy=0.0; std::size_t positiveCrossings=0;
 for(std::size_t i=16;i<rateProduced;++i){require(std::isfinite(rateConverted[2*i]),"conversión produce muestras finitas");rateEnergy+=double(rateConverted[2*i])*rateConverted[2*i];if(i>16 && rateConverted[2*(i-1)]<=0.0F && rateConverted[2*i]>0.0F)++positiveCrossings;}
 require(rateEnergy>1.0,"conversión conserva señal audible");
 const double measuredHz=static_cast<double>(positiveCrossings)*48000.0/static_cast<double>(rateProduced-16);
 require(measuredHz>970.0 && measuredHz<1030.0,"conversión conserva el tono de 1 kHz al cambiar la frecuencia de muestreo");
 // Downsampling 48 kHz -> 44.1 kHz: tone is preserved and out-of-band energy is attenuated.
 heart::SampleRateConverter downConvert;
 require(downConvert.configure(48000,44100),"configura conversion descendente 48 a 44.1 kHz");
 std::array<float,8192> downSource{}, downOutput{};
 for(std::size_t i=0;i<4096;++i){float v=.25F*std::sin(2.0F*3.14159265F*1000.0F*static_cast<float>(i)/48000.0F);downSource[2*i]=v;downSource[2*i+1]=v;}
 std::size_t downConsumed=0;
 const auto downMade=downConvert.process(downSource.data(),4096,downOutput.data(),4096,downConsumed);
 require(downMade>3700 && downMade<3800,"genera la cantidad correcta de frames al reducir frecuencia");
 std::size_t downCrossings=0;
 for(std::size_t i=16;i<downMade;++i)if(i>16&&downOutput[2*(i-1)]<=0.0F&&downOutput[2*i]>0.0F)++downCrossings;
 const double downHz=static_cast<double>(downCrossings)*44100.0/static_cast<double>(downMade-16);
 require(downHz>970.0&&downHz<1030.0,"conserva tono al reducir frecuencia");
 heart::SampleRateConverter aliasConvert;
 require(aliasConvert.configure(48000,44100),"configura filtro anti-alias descendente");
 std::array<float,8192> aliasInput{}, aliasOutput{};
 for(std::size_t i=0;i<4096;++i){float v=std::sin(2.0F*3.14159265F*23000.0F*static_cast<float>(i)/48000.0F);aliasInput[2*i]=v;aliasInput[2*i+1]=v;}
 std::size_t aliasUsed=0; const auto aliasMade=aliasConvert.process(aliasInput.data(),4096,aliasOutput.data(),4096,aliasUsed);
 double aliasEnergy=0.0; for(std::size_t i=32;i<aliasMade;++i)aliasEnergy+=double(aliasOutput[2*i])*aliasOutput[2*i];
 require(aliasMade>3600&&aliasEnergy/static_cast<double>(aliasMade-32)<0.04,"atenúa frecuencias sobre Nyquist al reducir frecuencia");
 // Streaming in chunks must match one continuous conversion (including FIR history).
 heart::SampleRateConverter wholeRate, chunkRate;
 require(wholeRate.configure(48000,44100)&&chunkRate.configure(48000,44100),"configura conversores para prueba por bloques");
 std::array<float,8192> wholeRateOut{}, chunkRateOut{};
 std::size_t wholeRateUsed=0;
 const auto wholeRateMade=wholeRate.process(downSource.data(),4096,wholeRateOut.data(),4096,wholeRateUsed);
 std::size_t inOffset=0,outOffset=0;
 while(inOffset<4096 && outOffset<4096){
  const auto inCount=std::min<std::size_t>(512,4096-inOffset); std::size_t used=0;
  const auto madeNow=chunkRate.process(downSource.data()+inOffset*2,inCount,chunkRateOut.data()+outOffset*2,4096-outOffset,used);
  inOffset+=used; outOffset+=madeNow;
  if(used==0) break;
 }
 require(outOffset==wholeRateMade,"conversión por bloques conserva cantidad de frames");
 for(std::size_t i=0;i<wholeRateMade*2;++i)require(std::abs(chunkRateOut[i]-wholeRateOut[i])<1e-5F,"conversión por bloques conserva continuidad FIR");
 std::size_t nullConsumed=99;
 require(downConvert.process(nullptr,32,downOutput.data(),32,nullConsumed)==0&&nullConsumed==0,"rechaza entrada nula sin consumir frames");
 require(!rateConvert.configure(1000,48000),"rechaza frecuencia de entrada inválida");
 require(!rateConvert.configured(),"configuración inválida desactiva el conversor");
 require(rateConvert.configure(48000,48000),"acepta conversión identidad");
 std::size_t identityConsumed=0;
 const auto identityMade=rateConvert.process(rateSource.data(),128,rateConverted.data(),128,identityConsumed);
 require(identityMade>100 && identityMade<128,"conversión identidad mantiene el flujo con latencia FIR acotada");
 // Playback-rate FIR resampler: coupled speed/pitch with anti-alias filtering.
 heart::PlaybackRate fast; require(fast.setRate(2.0F),"acepta speed-up 2x");
 std::array<float,128> ramp{}; for(std::size_t i=0;i<64;++i) ramp[2*i]=ramp[2*i+1]=static_cast<float>(i);
 std::array<float,128> rateOut{}; std::size_t consumed=0;
 auto made=fast.process(ramp.data(),64,rateOut.data(),64,consumed);
 require(made>0 && made<32,"speed-up reduce cantidad de muestras");
 require(consumed>0 && consumed<=64,"resampler informa consumo de entrada");
 for(std::size_t i=0;i<made*2;++i) require(std::isfinite(rateOut[i]),"FIR produce muestras finitas");
 heart::PlaybackRate slow; require(slow.setRate(0.5F),"acepta slowed 0.5x");
 std::array<float,128> slowOut{}; made=slow.process(ramp.data(),64,slowOut.data(),64,consumed);
 require(made>32,"slowed produce mas muestras que la entrada a 1x");
 require(!slow.setRate(0.1F),"rechaza velocidad fuera de rango");
 // Processing the same source in chunks must match one continuous pass.
 std::array<float,160> source{}; for(std::size_t i=0;i<80;++i){float v=std::sin(0.07F*static_cast<float>(i));source[2*i]=v;source[2*i+1]=-v;}
 heart::PlaybackRate continuous; require(continuous.setRate(0.75F),"configura FIR continuo");
 std::array<float,160> wholeOut{}; std::size_t wholeUsed=0;
 auto wholeMade=continuous.process(source.data(),80,wholeOut.data(),80,wholeUsed);
 heart::PlaybackRate chunked; require(chunked.setRate(0.75F),"configura FIR por bloques");
 std::array<float,160> chunkOut{}; std::size_t chunkMade=0, offset=0, remaining=80;
 while (remaining > 8 && chunkMade < 80) {
  const std::size_t chunkFrames=std::min<std::size_t>(24,remaining);
  std::size_t used=0;
  auto produced=chunked.process(source.data()+offset*2,chunkFrames,chunkOut.data()+chunkMade*2,80-chunkMade,used);
  chunkMade+=produced; offset+=used; remaining-=used;
  if (used==0) break;
 }
 require(chunkMade==wholeMade,"procesamiento por bloques conserva el numero de muestras");
 for(std::size_t i=0;i<wholeMade*2;++i) require(std::abs(chunkOut[i]-wholeOut[i])<1e-5F,"procesamiento por bloques conserva continuidad FIR");
 // A high-frequency tone above the new Nyquist is attenuated when rate > 1.
 heart::PlaybackRate antiAlias; require(antiAlias.setRate(2.0F),"configura filtro anti-alias");
 std::array<float,2048> highTone{}, filtered{};
 for(std::size_t i=0;i<1024;++i){float v=std::sin(2.0F*3.14159265F*18000.0F*static_cast<float>(i)/48000.0F);highTone[2*i]=highTone[2*i+1]=v;}
 std::size_t aaUsed=0; auto aaMade=antiAlias.process(highTone.data(),1024,filtered.data(),1024,aaUsed);
 double energy=0; for(std::size_t i=32;i<aaMade;++i) energy+=double(filtered[2*i])*filtered[2*i];
 require(aaMade>100 && energy/static_cast<double>(aaMade-32)<0.02,"FIR reduce aliasing de frecuencias fuera de banda");
 heart::Engine e; std::array<float,4> bypass{.1F,-.2F,.3F,-.4F},original=bypass;e.process(bypass.data(),2);require(bypass==original,"bypass exacto");
 heart::Settings s;s.directMode=false;s.preampDb=6;s.outputCeilingDb=-1;s.limiterEnabled=true;s.lookaheadMs=0.0F;require(e.configure(s),"config valida");
 std::array<float,4> hot{.99F,-.99F,.8F,-.8F};e.process(hot.data(),2);for(float x:hot)require(std::isfinite(x),"salida finita");require(std::abs(hot[0])<=.9001F&&std::abs(hot[1])<=.9001F,"techo sample peak aproximado");
 // Lookahead delays the signal and catches a transient before its delayed output.
 heart::Engine look; heart::Settings ls; ls.directMode=false; ls.outputCeilingDb=-1.0F; ls.lookaheadMs=1.0F; ls.limiterEnabled=true;
 require(look.configure(ls),"config lookahead"); require(look.latencyFrames()==48,"informa latencia lookahead a 48 kHz"); std::array<float,256> transient{}; transient[40]=1.0F; transient[41]=1.0F;
 look.process(transient.data(),128); require(std::abs(transient[40+96])<=.9001F,"lookahead limita transitorio");
 require(std::abs(transient[40])<1e-6F,"lookahead aporta latencia prevista"); heart::Settings zeroLook=ls; zeroLook.lookaheadMs=0.0F; require(!look.postSettings(zeroLook),"rechaza cambio de lookahead durante reproduccion"); require(look.latencyFrames()==48,"mantiene latencia hasta detener el stream"); require(look.configure(zeroLook),"reconfigura lookahead con stream detenido"); require(look.latencyFrames()==0,"actualiza latencia al reconfigurar stream detenido"); heart::Settings unsafeLook=ls; unsafeLook.lookaheadMs=2.0F; require(!look.postSettings(unsafeLook),"rechaza cambio brusco de lookahead durante reproduccion");

 require(!e.setBand(0,{1000,3,0,true}),"rechaza Q invalido");require(e.setBand(5,{1000,3,1,true}),"acepta EQ valida");
 require(e.postBand(5,{1200,2,1,true}),"encola cambio EQ en vivo");std::array<float,256> block{};block.fill(.1F);e.process(block.data(),128);for(float x:block)require(std::isfinite(x),"EQ live produce salida finita");
 // A filter update must crossfade rather than create a discontinuity at the block edge.
 heart::Engine smooth; heart::Settings smoothSettings; smoothSettings.directMode=false; smoothSettings.limiterEnabled=false;
 require(smooth.configure(smoothSettings),"config motor crossfade");
 require(smooth.setBand(5,{1000,6,1,true}),"EQ inicial para crossfade");
 std::array<float,512> tone{}; for(std::size_t i=0;i<tone.size()/2;++i){float v=.2F*std::sin(2.0F*3.14159265F*440.0F*float(i)/48000.0F);tone[2*i]=v;tone[2*i+1]=v;}
 smooth.process(tone.data(),tone.size()/2); float before=tone.back();
 require(smooth.postBand(5,{1000,-12,1,true}),"encola cambio fuerte EQ");
 std::array<float,512> after{}; for(std::size_t i=0;i<after.size()/2;++i){std::size_t n=tone.size()/2+i;float v=.2F*std::sin(2.0F*3.14159265F*440.0F*float(n)/48000.0F);after[2*i]=v;after[2*i+1]=v;}
 smooth.process(after.data(),after.size()/2); require(std::abs(after[0]-before)<.08F,"crossfade evita salto brusco en cambio EQ"); for(float x:after)require(std::isfinite(x),"crossfade salida finita");
 // Leaving exact bypass must not leak audio buffered by an earlier DSP run.
 heart::Engine noLeak; heart::Settings nl; nl.directMode=false; nl.lookaheadMs=5.0F; nl.limiterEnabled=false;
 require(noLeak.configure(nl),"config prueba anti audio antiguo");
 std::array<float,512> oldAudio{}; oldAudio.fill(.7F); noLeak.process(oldAudio.data(),256);
 require(noLeak.postDirectMode(true),"activa bypass exacto");
 std::array<float,8> bypassBlock{.11F,.12F,.13F,.14F,.15F,.16F,.17F,.18F};
 auto bypassCopy=bypassBlock; noLeak.process(bypassBlock.data(),4); require(bypassBlock==bypassCopy,"bypass conserva muestras");
 require(noLeak.postDirectMode(false),"sale de bypass");
 std::array<float,8> fresh{}; fresh.fill(.2F); noLeak.process(fresh.data(),4);
 for(float x:fresh) require(std::abs(x)<1e-7F,"no reproduce audio antiguo al volver de bypass");

 heart::Settings bad=s;bad.sampleRate=96000;require(!e.postSettings(bad),"rechaza cambio de sample rate en vivo");
 heart::Engine concurrent;require(concurrent.configure(s),"config concurrente");std::atomic<bool> start{false};std::thread producer([&]{while(!start.load(std::memory_order_acquire)){} for(int i=0;i<20000;++i){(void)concurrent.postDirectMode((i&1)!=0);(void)concurrent.postLimiterEnabled((i&1)==0);(void)concurrent.postBand(4,{500.0F+float(i%100),float(i%7),1.0F,true});}});
 start.store(true,std::memory_order_release);std::array<float,256> audio{};for(int i=0;i<20000;++i){audio.fill(.05F);concurrent.process(audio.data(),128);for(float x:audio)require(std::isfinite(x),"audio concurrente finito");}producer.join();
 std::array<float,4> invalid{std::numeric_limits<float>::quiet_NaN(),std::numeric_limits<float>::infinity(),-.2F,.2F};require(concurrent.postDirectMode(false),"encola salida de bypass");concurrent.process(invalid.data(),2);for(float x:invalid)require(std::isfinite(x),"limpia NaN e infinito");
 auto m=concurrent.metering();require(std::isfinite(m.inputRms)&&std::isfinite(m.outputRms),"medidores finitos");
 std::cout<<"HEART DSP: pruebas aprobadas\n";
}
