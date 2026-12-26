// The driver keeps its promises: same frames in every run, going back changes nothing, and controllers matter.
// SPDX-License-Identifier: GPL-3.0-or-later
#include "../../runtime/driver/script.h"
#include <cstdio>
#include <vector>
using namespace driver;
static int checks, bad;
static void check(const char* what, bool ok) { ++checks; if (!ok) { if (++bad <= 10) printf("BAD %s\n", what); } }
static std::string said;
static void keep(const char* s, size_t n) { said.append(s, n); }
static Pads play(uint64_t f, uint32_t salt = 0) {
  uint32_t v = (uint32_t)(f / 5 + 1) * 2654435761u + salt * 40503u; v ^= v >> 15; v *= 0x2C1B3C6Du; v ^= v >> 13;
  Pads p;
  p.player[0] = {os::PadKind::GameCube, v & 3, (float)(int)(v >> 4 & 127) / 64 - 1, 0, 0, 0, 0, 0};
  p.player[1] = {os::PadKind::Pro, v >> 11 & 3, (float)(int)(v >> 13 & 127) / 64 - 1, 0, 0, 0, 0, 0};
  return p;
}
int main(int argc, char** argv) {
  if (argc != 3) return 2;
  const char* image = argv[1];
  constexpr uint32_t N = 600;
  os::print = keep;
  check("nothing works before the start", step({}) == Step::Not_started && !restore(0) && frame() == 0 && threads().empty());
  std::vector<Hashes> truth;
  bool moving = true;
  for (int run = 0; run < 2; ++run) {
    check("starts", start(image, {}) && frame() == 0);
    bool same = true;
    uint32_t before = 0;
    for (uint32_t f = 0; f < N; ++f) {
      check("frame completes", step(play(f)) == Step::Done && frame() == f + 1);
      if (!run) truth.push_back(hashes()); else same &= hashes() == truth[f];
      if (f >= 10) moving &= pictures() == before + 1;
      before = pictures();
    }
    check("two runs agree on every frame", same);
  }
  check("one picture in each frame", moving);
  check("the GamePad is there", said.find("GamePad found") != std::string::npos);
  bool differ = true;
  for (uint32_t f = 11; f < N; ++f) differ &= truth[f].memory != truth[f - 1].memory;
  check("no two frames in a row are the same", differ);
  bool sound = true;
  for (uint32_t f = 11; f < N; ++f) sound &= truth[f].heard != truth[f - 1].heard;
  check("the sound is in the hashes", sound);

  start(image, {});
  uint32_t wrong = 0, compared = 0;
  for (uint32_t f = 0; f < N + 7; ++f) {                 // go back 7 on every frame, with wrong guesses in between
    const uint32_t from = f < 7 ? 0 : f - 7;
    if (f) check("goes back", restore(from) && frame() == from);
    for (uint32_t k = from; k <= f; ++k) {
      const bool known = k == from && f >= 7;
      capture();
      step(play(k, known ? 0 : k + 1));
      if (known) { ++compared; wrong += !(hashes() == truth[k]); }
    }
  }
  check("going back changes nothing", compared == N && wrong == 0);
  check("a capture that does not exist", !restore(1) && !restore(5000));
  capture(); const uint64_t here = frame(); const Hashes was = hashes();
  capture(); step({}); check("capturing twice", restore(here) && frame() == here && hashes() == was);

  // Frame 102 differs, then 197 frames are the same again. Controller buffers have long been overwritten, so
  // what is still different is the game itself. The last case is the control: a stick this game never looks at.
  const auto after = [&](int what) {
    start(image, {});
    for (uint32_t f = 0; f < 300; ++f) {
      Pads p = play(f);
      if (f == 102) { if (what == 1) p.player[0].left_x = -p.player[0].left_x + 0.3f; if (what == 2) p.player[1].buttons ^= os::PAD_B; if (what == 3) p.player[1].right_x = 0.9f; }
      step(p);
    }
    return hashes();
  };
  const Hashes plain = after(0);
  check("plain run agrees", plain == truth[299]);
  check("player 1's stick changes the game", !(after(1).memory == plain.memory));
  check("player 2's button changes the game", !(after(2).memory == plain.memory));
  check("a stick the game ignores changes nothing", after(3) == plain);

  Pads stop; stop.player[0] = {os::PadKind::GameCube, os::PAD_PLUS | os::PAD_A};
  start(image, {}); for (int i = 0; i < 20; ++i) step({});
  Step s = Step::Done; for (int i = 0; i < 5 && s == Step::Done; ++i) s = step(stop);
  uint32_t code = 0; check("the game ends", s == Step::Ended && os::finished(&code) && code == 5 && step({}) == Step::Ended);
  start(image, {}); for (int i = 0; i < 20; ++i) { capture(); step({}); }
  stop.player[0].buttons = os::PAD_PLUS; for (int i = 0; i < 5; ++i) step(stop);
  const uint32_t still = pictures(); for (int i = 0; i < 10; ++i) step({});
  check("a game that stands still shows no pictures", pictures() == still && threads().find("waits for") != std::string::npos);
  check("and can still go back", restore(19) && step({}) == Step::Done && step({}) == Step::Done && pictures() > still - 6);

  Script script; std::string problem;
  check("the script is read", script.read(argv[2], problem) && script.changes.size() == 4 && script.id);
  const Pads a = script.at(0), b = script.at(119), c = script.at(120), d = script.at(5000);
  check("the script holds", a.player[0].kind == os::PadKind::GameCube && !b.player[0].buttons && c.player[0].buttons == (os::PAD_A | os::PAD_UP) && c.player[0].left_x == -1 && d.player[1].kind == os::PadKind::Pro && d.player[1].left_trigger == 0.5f && !d.player[0].buttons);
  printf("%d checks, %d bad\n", checks, bad);
  return bad != 0;
}
