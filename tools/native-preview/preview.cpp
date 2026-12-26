#define NOMINMAX
#include <map>
#include <string>
#include <set>
#include <sstream>
#include <filesystem>
// Plays the game with no picture, no sound and an input script, and writes down a hash of every frame.
//
//     headless --image image.bin --script input.txt --frames N --log out.txt [--game game.wua] [--saves folder]
//              [--time ticks] [--from frame] [--check-restore every]
//
// --saves is only read: this program never changes it. Without it the game finds no save data.
// --from: log only from that frame on, for example the start of a match. The frames before it still run.
// --check-restore E: after every E frames go back 7 and play them again; they must end the same.
// Two runs with the same arguments must write identical logs. The log has hashes and counts, no game data. Times and
// the game's own messages go to stderr. Exit: 0 all frames done, 1 the game stopped or a check failed, 2 wrong use.
// SPDX-License-Identifier: GPL-3.0-or-later
#include "runtime/driver/script.h"
#include "runtime/driver/graphics_probe.h"
#include "draw_probe.h"
#include "game.h"
#include <charconv>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <memory>
#ifndef S4_REVISION
#define S4_REVISION "unknown"
#endif
#ifndef S4_BUILD
#define S4_BUILD "unknown"
#endif

#ifdef _WIN32
#include <windows.h>
#include <shellapi.h>
// Windows gives main() names in an old code page. The .wua and the saves folder want UTF-8.
static std::vector<std::string> arguments(int, char**) {
  int n = 0;
  std::vector<std::string> out;
  wchar_t** w = CommandLineToArgvW(GetCommandLineW(), &n);
  for (int i = 0; w && i < n; ++i) {
    std::string s((size_t)WideCharToMultiByte(CP_UTF8, 0, w[i], -1, nullptr, 0, nullptr, nullptr), 0);
    WideCharToMultiByte(CP_UTF8, 0, w[i], -1, s.data(), (int)s.size(), nullptr, nullptr);
    s.pop_back();
    out.push_back(s);
  }
  LocalFree(w);
  return out;
}
#else
static std::vector<std::string> arguments(int argc, char** argv) { return {argv, argv + argc}; }
#endif

static bool number(const char* text, uint64_t& v) {
  const char* end = text + std::strlen(text);
  const auto r = std::from_chars(text, end, v);
  return r.ec == std::errc{} && r.ptr == end;
}
static const char* platform() {
#if defined(_WIN32) && defined(__x86_64__)
  return "windows x86-64";
#elif defined(__APPLE__)
  return "apple arm64";
#elif defined(__aarch64__)
  return "linux arm64";
#else
  return "linux x86-64";
#endif
}
unsigned long long diagnostic_frame = 0;
static void messages(const char* s, size_t n) { std::fwrite(s, 1, n, stderr); }
static driver::GraphicsProbe graphics;
static std::unique_ptr<gfx::DrawProbe> draw_probe;
static decltype(gfx::sink) hash_commands;
#include "draw_bridge.h"

namespace preview {
using namespace std;
using namespace gfx;
using namespace gfx::latte;
int idx(const DrawPacket& p,int i){
 auto& d=p.draw;
 if(!d.indexed)return d.first+i;
 int stride=d.index_format&1?4:2;
 auto ptr=ppc::span(d.indices+i*stride,stride,false);
 if(!ptr)return -1;
 unsigned x=0;
 for(int j=0;j<stride;j++)x=x*256+ptr[d.index_format<2?stride-1-j:j];
 if(p.bindings.restart_set&&x==p.bindings.restart)return -1;
 return d.first+x;
}
#include "bmp.h"
int width=960,height=540;
vector<unsigned> canvas(width*height);
#include "mesh.h"

set<uint64_t> requested;
int draws=0,meshdraws=0,unsupported=0;
void begin(){
 draws=meshdraws=unsupported=0;
 skins.clear();
 fill(canvas.begin(),canvas.end(),0);
 fill(zmem.begin(),zmem.end(),1e10f);
}
void collect_frame(const DrawPacket& packet,void*) {
 if(!requested.count(diagnostic_frame))return;
 DrawPacket p=packet;
 auto& d=p.draw; auto& b=p.bindings;
 ++draws;
 if(d.shape==1){mesh(p,draws);return;}
 if(d.shape==6&&d.count==3)return;
 auto vp=[&](int k){return bit_cast<float>(b.viewport[k]);};
 if(!isfinite(vp(0)) || vp(0)<800 || vp(0)>1000)return;
 if(mesh(p,draws)){++meshdraws;return;}
 if(b.color_control & 16)return;
 for(int k=0;k<4;k++)b.viewport[k]=bit_cast<uint32_t>(vp(k)*width/1920.0f);
 b.scissor={0x80000000u,(unsigned)((height<<16)|width)};
 Raster raster(p);
 if(!raster.submit(canvas,width,height,{}))++unsupported;
}
void output(){
 auto covered=count_if(canvas.begin(),canvas.end(),[](uint32_t c){return (c>>8)!=0;});
 fprintf(stderr,"CPU frame %llu submitted %d meshes %d unsupported %d nonblack %zu\\n",diagnostic_frame,draws,meshdraws,unsupported,size_t(covered));
 if(!covered)return;
 auto file=string("screens/")+to_string(diagnostic_frame)+".bmp";
 save_image(file.c_str(),canvas,width,height);
}
}
static gfx::DrawBridge observer(preview::collect_frame,nullptr,true);
static bool selected(unsigned long long f){return preview::requested.count(f)!=0;}
static void inspect(const uint32_t* w, size_t n) {
  hash_commands(w, n); if(selected(diagnostic_frame)||selected(diagnostic_frame+1))observer.submit(w,n);
  if (draw_probe) draw_probe->submit(w, n);
  if (n && (w[0] & 0xFF000000) == gfx::MARK && (w[0] & 4095) + 1 == n)
    graphics.command(w[0] >> 12 & 4095, w + 1, (uint32_t)n - 1);
}

#define NOMINMAX
#include <windows.h>
static LONG CALLBACK record_fault(EXCEPTION_POINTERS* p) {
 auto e=p->ExceptionRecord;
 if(e->ExceptionCode!=EXCEPTION_ACCESS_VIOLATION && e->ExceptionCode!=EXCEPTION_STACK_OVERFLOW) return EXCEPTION_CONTINUE_SEARCH;
 auto pc=(uintptr_t)e->ExceptionAddress;
 auto base=(uintptr_t)GetModuleHandleW(nullptr);
 auto guest=(uintptr_t)ppc::g_memory;
 auto a=e->ExceptionInformation[1];
 std::fprintf(stderr,"fault frame=%llu code=%lx offset=%llx op=%llu guest_delta=%llx stack_distance=%lld\n",diagnostic_frame,e->ExceptionCode,pc-base,e->ExceptionInformation[0],a-guest,(long long)(a-p->ContextRecord->Rsp));
 std::fflush(stderr);
 return EXCEPTION_CONTINUE_SEARCH;
}
int main(int argc, char** argv) {
  AddVectoredExceptionHandler(1,record_fault);
  SetErrorMode(SEM_NOGPFAULTERRORBOX);

#ifdef _WIN32
  SetErrorMode(SEM_FAILCRITICALERRORS | SEM_NOGPFAULTERRORBOX | SEM_NOOPENFILEERRORBOX);
#endif
  const char *image = nullptr, *script_path = nullptr, *log_path = nullptr;
  uint64_t frames = 0, from = 0, every = 0, time = 0;
  os::Options options;
  bool inspect_draws = false;
  const std::vector<std::string> args = arguments(argc, argv);
  for (size_t i = 1; i < args.size(); i += 2) {
    const std::string k = args[i];
    if (k == "--probe-update-only") { options.probe_update_only = true; --i; continue; }
    if (k == "--probe-draws") { inspect_draws = true; --i; continue; }
    const char* v = i + 1 < args.size() ? args[i + 1].c_str() : nullptr;
    bool ok = v != nullptr;
    if (!ok) {}
    else if (k == "--image") image = v;
    else if (k == "--script") script_path = v;
    else if (k == "--log") log_path = v;
    else if (k == "--game") options.game = v;
    else if (k == "--probe-base-files") options.partial_archives = v;
    else if (k == "--saves") options.saves = v;
    else if (k == "--frames") ok = number(v, frames);
    else if (k == "--from") ok = number(v, from);
    else if (k == "--time") ok = number(v, time);
    else if (k == "--check-restore") ok = number(v, every) && every >= 7 && every <= 1000000;
    else ok = false;
    if (!ok) { std::fprintf(stderr, "wrong argument: %s\n", k.c_str()); return 2; }
  }
  if (!image || !script_path || !log_path || !frames || from >= frames || frames > 100000000) { std::fputs("needs --image, --script, --log and --frames, with --from below --frames\n", stderr); return 2; }
  options.start_time = time;
  if (options.partial_archives && !options.probe_update_only) { std::fputs("--probe-base-files requires --probe-update-only\n", stderr); return 2; }
  if (inspect_draws && !options.probe_update_only) { std::fputs("--probe-draws requires --probe-update-only\n", stderr); return 2; }
  if (options.probe_update_only) {
    if (!options.game) { std::fputs("a partial boot probe requires --game\n", stderr); return 2; }
    std::fputs("DIAGNOSTIC: incomplete base title. Excluded from gameplay and replay acceptance.\n", stderr);
    if (options.partial_archives) std::fputs("Testing four additional data archives.\n", stderr);
  }
  driver::Script script;
  std::string problem;
  if (!script.read(script_path, problem)) { std::fprintf(stderr, "%s\n", problem.c_str()); return 2; }
  FILE* log = std::fopen(log_path, "wb");
  if (!log) { std::fprintf(stderr, "cannot write %s\n", log_path); return 2; }
  os::print = messages;
  if (!driver::start(image, options)) return 1;
  hash_commands = gfx::sink;
  std::filesystem::create_directories("screens");
  const char* frames_list=std::getenv("S4_PREVIEW");
  std::istringstream stream(frames_list?frames_list:"1500 1900 3050 3110");
  uint64_t chosen;
  while(stream>>chosen)preview::requested.insert(chosen);

  if (inspect_draws) draw_probe = std::make_unique<gfx::DrawProbe>();
  if (options.probe_update_only) std::fputs("diagnostic incomplete base title\n", log);
  int missing = 0;
  for (uint32_t i = 0; i < game::import_count; ++i) missing += !game::import_list[i].is_data && !os::written(game::import_list[i].module, game::import_list[i].name);
  std::fprintf(log, "s4 frame log 1\nrevision %s\nbuild %s\nplatform %s\nstart_memory %016llX\nscript %016llX\nstart_time %llu\nfrom %llu\nframes %llu\nsystem_functions_missing %d\nframe pictures memory threads drawn heard\n", S4_REVISION, S4_BUILD, platform(),
               (unsigned long long)driver::hashes().memory, (unsigned long long)script.id, (unsigned long long)time, (unsigned long long)from, (unsigned long long)frames, missing);
  std::fflush(log);
  const auto t0 = std::chrono::steady_clock::now();
  uint64_t restores = 0, different = 0;
  driver::Hashes last{};
  while (driver::frame() < frames) {
    const uint64_t f = driver::frame(); diagnostic_frame = f;
    if (every) driver::capture();
    { graphics.begin_frame(); gfx::sink = inspect; }
    if(selected(f))preview::begin();
    const driver::Step s = driver::step(script.at(f));
    if(selected(f)&&s==driver::Step::Done)preview::output();
    {
      gfx::sink = hash_commands;  // exclude the seven replayed frames from the counters
      if (s != driver::Step::Done || (f + 1) % 120 == 0 || f + 1 == frames)
        graphics.report(driver::frame());
    }
    if (s != driver::Step::Done) {
      uint32_t code = 0; os::finished(&code);
      std::fprintf(log, "stopped in frame %llu: %s\n", (unsigned long long)f, s == driver::Step::Ended ? "the game ended" : "no thread can run");
      std::fclose(log);
      std::fprintf(stderr, "\nstopped in frame %llu: %s, code %u\n%s", (unsigned long long)f, s == driver::Step::Ended ? "the game ended" : "no thread can run", code, driver::threads().c_str());
      return 1;
    }
    if (f < from && !every) continue;                    // hashing takes time
    last = driver::hashes();
    if (f >= from) std::fprintf(log, "%llu %u %016llX %016llX %016llX %016llX\n", (unsigned long long)f, driver::pictures(), (unsigned long long)last.memory, (unsigned long long)last.threads, (unsigned long long)last.drawn, (unsigned long long)last.heard);
    if (f >= 2630 || f % 600 == 0 || options.probe_update_only) std::fflush(log);
    if (every && driver::frame() % every == 0) {
      if (!driver::restore(driver::frame() - 7)) { std::fputs("a capture is missing\n", stderr); return 1; }
      for (int i = 0; i < 7; ++i) { driver::capture(); if (driver::step(script.at(driver::frame())) != driver::Step::Done) break; }
      ++restores;
      if (driver::frame() != f + 1 || !(driver::hashes() == last)) { if (++different <= 3) std::fprintf(stderr, "frame %llu differs after going back 7\n", (unsigned long long)f); }
    }
  }
  if (every) std::fprintf(log, "restores %llu different %llu\n", (unsigned long long)restores, (unsigned long long)different);
  std::fputs("complete\n", log);
  const bool written = !std::ferror(log);
  if (std::fclose(log) || !written) { std::fputs("the log could not be written\n", stderr); return 1; }
  const double seconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
  if (draw_probe) draw_probe->report();
  std::fprintf(stderr, "\n%llu frames in %.1f s, %u pictures asked for\n", (unsigned long long)frames, seconds, driver::pictures());
  return different ? 1 : 0;
}
