/**
 * Host tests for the well-tank probe frame and the defrost schedule.
 *
 * Build & run (from Master/tests):
 *   make wellware_tests && ./wellware_tests
 */
#include "../../WellWare/Ntc.h"
#include "../../WellWare/Proto.h"
#include "../lib/DefrostSched.h"
#include "TestHarness.h"

#include <fstream>
#include <iterator>
#include <string>

TEST(master_proto_header_matches_probe) {
  std::ifstream probe("../../WellWare/Proto.h");
  if (!probe.is_open())
    probe.open("WellWare/Proto.h");
  std::ifstream master("../lib/WellWareProto.h");
  if (!master.is_open())
    master.open("Master/lib/WellWareProto.h");
  EXPECT_TRUE(probe.is_open());
  EXPECT_TRUE(master.is_open());
  const std::string a((std::istreambuf_iterator<char>(probe)),
                      std::istreambuf_iterator<char>());
  const std::string b((std::istreambuf_iterator<char>(master)),
                      std::istreambuf_iterator<char>());
  EXPECT_TRUE(a == b);
}

TEST(hello_roundtrip) {
  uint8_t frame[wellware::HELLO_LEN];
  wellware::writeHello(0x03, frame);
  uint8_t mask = 0;
  EXPECT_TRUE(wellware::parseHello(frame, wellware::HELLO_LEN, mask));
  EXPECT_EQ(mask, 0x03);
}

TEST(hello_bad_checksum_rejected) {
  uint8_t frame[wellware::HELLO_LEN];
  wellware::writeHello(0x03, frame);
  frame[4] = static_cast<uint8_t>(frame[4] + 1);
  uint8_t mask = 0;
  EXPECT_FALSE(wellware::parseHello(frame, wellware::HELLO_LEN, mask));
}

TEST(temp_roundtrip_and_missing) {
  int16_t temps[wellware::TEMP_SLOTS] = {42, -25, wellware::TEMP_MISSING, 80};
  uint8_t frame[wellware::TEMP_LEN];
  wellware::writeTemps(temps, frame);
  int16_t out[wellware::TEMP_SLOTS] = {};
  EXPECT_TRUE(wellware::parseTemps(frame, wellware::TEMP_LEN, out));
  EXPECT_EQ(out[wellware::Hood], 42);
  EXPECT_EQ(out[wellware::Bottom], -25);
  EXPECT_FALSE(wellware::tempOk(out[wellware::Pump]));
  EXPECT_EQ(out[wellware::Outside], 80);
}

TEST(temp_bad_checksum_rejected) {
  int16_t temps[wellware::TEMP_SLOTS] = {10, 20, 30, 40};
  uint8_t frame[wellware::TEMP_LEN];
  wellware::writeTemps(temps, frame);
  frame[wellware::TEMP_LEN - 1] ^= 0xFF;
  int16_t out[wellware::TEMP_SLOTS] = {};
  EXPECT_FALSE(wellware::parseTemps(frame, wellware::TEMP_LEN, out));
}

TEST(ntc_open_and_short_are_missing) {
  EXPECT_FALSE(wellware::tempOk(wellware::ntcDeci(0)));
  EXPECT_FALSE(wellware::tempOk(wellware::ntcDeci(1023)));
  EXPECT_TRUE(wellware::tempOk(wellware::ntcDeci(512)));
}

TEST(ntc_curve_matches_the_settled_checks) {
  EXPECT_EQ(wellware::ntcDeci(333), 230);
  EXPECT_EQ(wellware::ntcDeci(397), 207);
  EXPECT_EQ(wellware::ntcDeci(568), 27);
}

TEST(ntc_hot_side_reaches_the_ssr_thresholds) {
  EXPECT_EQ(wellware::ntcDeci(193), 400);
  EXPECT_EQ(wellware::ntcDeci(40), 897);
}

TEST(master_ntc_header_matches_probe_curve) {
  std::ifstream probe("../../WellWare/Ntc.h");
  if (!probe.is_open())
    probe.open("WellWare/Ntc.h");
  std::ifstream master("../lib/Ntc.h");
  if (!master.is_open())
    master.open("Master/lib/Ntc.h");
  EXPECT_TRUE(probe.is_open());
  EXPECT_TRUE(master.is_open());
  std::string a((std::istreambuf_iterator<char>(probe)),
                std::istreambuf_iterator<char>());
  std::string b((std::istreambuf_iterator<char>(master)),
                std::istreambuf_iterator<char>());
  const std::string probeInc = "#include \"Proto.h\"";
  const std::string masterInc = "#include \"WellWareProto.h\"";
  const auto aAt = a.find(probeInc);
  const auto bAt = b.find(masterInc);
  EXPECT_TRUE(aAt != std::string::npos);
  EXPECT_TRUE(bAt != std::string::npos);
  a.replace(aAt, probeInc.size(), "");
  b.replace(bAt, masterInc.size(), "");
  EXPECT_TRUE(a == b);
}

TEST(water_depth_from_sensor) {
  EXPECT_TRUE(defrost::waterDepthM(20) == 1.0f);
  EXPECT_TRUE(defrost::waterDepthM(65) == 0.5f);
  EXPECT_TRUE(defrost::waterDepthM(110) == 0.0f);
}

static defrost::Snap tank(float bottom, float hood, float pump) {
  defrost::Snap snap;
  snap.present = true;
  snap.bottomOk = true;
  snap.hoodOk = true;
  snap.pumpOk = true;
  snap.bottom = bottom;
  snap.hood = hood;
  snap.pump = pump;
  return snap;
}

TEST(freeze_line_runs_soon) {
  const defrost::Plan plan = defrost::schedule(tank(2.0f, 5.0f, 5.0f), 20);
  EXPECT_FALSE(plan.hold);
  EXPECT_EQ(plan.runtimeMin, 12);
  EXPECT_EQ(plan.breakMin, 15);
}

TEST(cold_pump_head_runs_even_when_the_tank_is_warm) {
  const defrost::Plan plan = defrost::schedule(tank(10.0f, 5.0f, 0.5f), 20);
  EXPECT_FALSE(plan.hold);
  EXPECT_EQ(plan.runtimeMin, 12);
  EXPECT_EQ(plan.breakMin, 15);
}

TEST(warm_tank_holds) {
  const defrost::Plan plan = defrost::schedule(tank(10.0f, 5.0f, 5.0f), 20);
  EXPECT_TRUE(plan.hold);
  EXPECT_EQ(plan.runtimeMin, 0);
}

TEST(measured_rate_break_is_60_then_30_when_hood_freezes) {
  defrost::Snap snap = tank(4.0f, 5.0f, 5.0f);
  snap.haveRate = true;
  snap.coolCPerHour = 1.0f;
  defrost::Plan plan = defrost::schedule(snap, 20);
  EXPECT_FALSE(plan.hold);
  EXPECT_EQ(plan.breakMin, 60);

  snap.hood = 0.0f;
  plan = defrost::schedule(snap, 20);
  EXPECT_EQ(plan.breakMin, 30);
}

TEST(fallback_heat_loss_clamps_break_to_360) {
  defrost::Snap snap = tank(4.0f, 0.0f, 5.0f);
  const defrost::Plan plan = defrost::schedule(snap, 20);
  EXPECT_FALSE(plan.hold);
  EXPECT_EQ(plan.runtimeMin, 12);
  EXPECT_EQ(plan.breakMin, 360);
}

TEST(unusable_readings_follow_the_freeze_season) {
  defrost::Snap snap;
  snap.present = true;
  snap.seasonKnown = true;
  snap.month = 1;
  defrost::Plan plan = defrost::schedule(snap, 20);
  EXPECT_FALSE(plan.hold);
  EXPECT_EQ(plan.breakMin, 50);

  snap.month = 7;
  plan = defrost::schedule(snap, 20);
  EXPECT_TRUE(plan.hold);
}

TEST(danger_latch_holds_until_the_water_is_safe) {
  bool held = false;
  defrost::Snap cold = tank(2.4f, 5.0f, 5.0f);
  EXPECT_TRUE(defrost::updateHold(cold, held));

  defrost::Snap mid = tank(4.0f, 5.0f, 5.0f);
  EXPECT_TRUE(defrost::updateHold(mid, held));

  defrost::Snap safe = tank(6.0f, 5.0f, 5.0f);
  EXPECT_FALSE(defrost::updateHold(safe, held));
}

int main() { return run_test_harness(); }
