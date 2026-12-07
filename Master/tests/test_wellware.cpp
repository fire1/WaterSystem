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
  int16_t temps[wellware::TEMP_SLOTS] = {};
  temps[wellware::Water] = 42;
  temps[wellware::MainPump] = -25;
  temps[wellware::Outside] = wellware::TEMP_MISSING;
  uint8_t frame[wellware::TEMP_LEN];
  wellware::writeTemps(temps, frame);
  int16_t out[wellware::TEMP_SLOTS] = {};
  EXPECT_TRUE(wellware::parseTemps(frame, wellware::TEMP_LEN, out));
  EXPECT_EQ(out[wellware::Water], 42);
  EXPECT_EQ(out[wellware::MainPump], -25);
  EXPECT_FALSE(wellware::tempOk(out[wellware::Outside]));
  EXPECT_EQ(frame[3], wellware::Water);
  EXPECT_EQ(frame[6], wellware::MainPump);
  EXPECT_EQ(frame[9], wellware::Outside);
}

TEST(temp_bad_address_rejected) {
  int16_t temps[wellware::TEMP_SLOTS] = {1, 2, 3};
  uint8_t frame[wellware::TEMP_LEN];
  wellware::writeTemps(temps, frame);
  frame[3] = 9;
  frame[wellware::TEMP_LEN - 1] =
      wellware::checksum(frame, wellware::TEMP_LEN - 1);
  int16_t out[wellware::TEMP_SLOTS] = {};
  EXPECT_FALSE(wellware::parseTemps(frame, wellware::TEMP_LEN, out));
}

TEST(temp_settled_mask_roundtrip) {
  int16_t temps[wellware::TEMP_SLOTS] = {82, 15, -15};
  uint8_t frame[wellware::TEMP_LEN];
  const uint8_t mask = static_cast<uint8_t>((1u << wellware::Water) |
                                             (1u << wellware::Outside));
  wellware::writeTemps(temps, frame, mask);
  EXPECT_EQ(frame[2] & 0x0F, wellware::TEMP_SLOTS);
  EXPECT_EQ(frame[2] >> 4, mask);
  int16_t out[wellware::TEMP_SLOTS] = {};
  uint8_t settled = 0;
  EXPECT_TRUE(wellware::parseTemps(frame, wellware::TEMP_LEN, out, &settled));
  EXPECT_EQ(out[wellware::Water], 82);
  EXPECT_EQ(out[wellware::MainPump], 15);
  EXPECT_EQ(out[wellware::Outside], -15);
  EXPECT_EQ(settled, mask);
}

TEST(temp_bad_checksum_rejected) {
  int16_t temps[wellware::TEMP_SLOTS] = {10, 20, 30};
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

TEST(ntc_hot_side_above_23c) {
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

static defrost::Snap tank(float water, float outside, float mainPump) {
  defrost::Snap snap;
  snap.present = true;
  snap.waterOk = true;
  snap.outsideOk = true;
  snap.mainPumpOk = true;
  snap.water = water;
  snap.outside = outside;
  snap.mainPump = mainPump;
  return snap;
}

TEST(freeze_line_runs_soon) {
  const defrost::Plan plan = defrost::schedule(tank(1.9f, 5.0f, 5.0f), 20);
  EXPECT_FALSE(plan.hold);
  EXPECT_EQ(plan.runtimeMin, 12);
  EXPECT_EQ(plan.breakMin, 15);
  EXPECT_TRUE(defrost::danger(tank(1.9f, 5.0f, 5.0f)));
  EXPECT_FALSE(defrost::danger(tank(2.0f, 5.0f, 5.0f)));
}

TEST(main_pump_at_freezing_blocks_its_start) {
  EXPECT_TRUE(defrost::mainPumpStartBlocked(tank(8.0f, 5.0f, 1.4f)));
  EXPECT_TRUE(defrost::mainPumpStartBlocked(tank(8.0f, 5.0f, 0.0f)));
  EXPECT_FALSE(defrost::mainPumpStartBlocked(tank(8.0f, 5.0f, 1.5f)));
  defrost::Snap missing = tank(8.0f, 5.0f, 0.0f);
  missing.mainPumpOk = false;
  EXPECT_FALSE(defrost::mainPumpStartBlocked(missing));
}

TEST(warm_water_keeps_the_selected_break) {
  const defrost::Plan atSix = defrost::schedule(tank(6.0f, 0.0f, 0.5f), 20);
  EXPECT_TRUE(atSix.hold);
  EXPECT_EQ(atSix.breakMin, 0);

  const defrost::Plan atTwo = defrost::schedule(tank(2.0f, -1.0f, 0.0f), 20);
  EXPECT_TRUE(atTwo.hold);
}

TEST(warm_tank_holds) {
  const defrost::Plan plan = defrost::schedule(tank(10.0f, 5.0f, 5.0f), 20);
  EXPECT_TRUE(plan.hold);
  EXPECT_EQ(plan.runtimeMin, 0);
}

TEST(water_above_freeze_does_not_use_the_short_break) {
  defrost::Snap snap = tank(4.0f, 0.0f, 5.0f);
  snap.haveRate = true;
  snap.coolCPerHour = 1.0f;
  const defrost::Plan plan = defrost::schedule(snap, 20);
  EXPECT_TRUE(plan.hold);
  EXPECT_EQ(plan.breakMin, 0);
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

TEST(danger_latch_releases_at_2c) {
  bool held = false;
  EXPECT_TRUE(defrost::updateHold(tank(1.9f, 0.0f, 0.5f), held));
  EXPECT_FALSE(defrost::updateHold(tank(2.0f, 0.0f, 0.5f), held));
  EXPECT_FALSE(defrost::updateHold(tank(6.0f, 0.0f, 0.5f), held));
}

int main() { return run_test_harness(); }
