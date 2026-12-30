/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <apps/normal/system/health/hr_chart.h>
#include <pbl_test.h>
#include <pebble/applib/graphics/framebuffer.h>

// Clustering
//////////////////////

PBL_TEST(health_hr_chart, cluster_empty) {
  HealthHrChartCluster clusters[4];
  pbl_test_assert_eq(health_hr_chart_cluster(nullptr, 0, clusters, 4), 0);
}

PBL_TEST(health_hr_chart, cluster_single) {
  uint8_t bpm[] = {72};
  HealthHrChartCluster clusters[4];
  pbl_test_assert_eq(health_hr_chart_cluster(bpm, 1, clusters, 4), 1);
  pbl_test_assert_eq(clusters[0].min_bpm, 72);
  pbl_test_assert_eq(clusters[0].max_bpm, 72);
}

PBL_TEST(health_hr_chart, cluster_tight) {
  uint8_t bpm[] = {66, 61, 63};
  HealthHrChartCluster clusters[4];
  pbl_test_assert_eq(health_hr_chart_cluster(bpm, 3, clusters, 4), 1);
  pbl_test_assert_eq(clusters[0].min_bpm, 61);
  pbl_test_assert_eq(clusters[0].max_bpm, 66);
}

PBL_TEST(health_hr_chart, cluster_outlier) {
  uint8_t bpm[] = {64, 95, 62};
  HealthHrChartCluster clusters[4];
  pbl_test_assert_eq(health_hr_chart_cluster(bpm, 3, clusters, 4), 2);
  pbl_test_assert_eq(clusters[0].min_bpm, 62);
  pbl_test_assert_eq(clusters[0].max_bpm, 64);
  pbl_test_assert_eq(clusters[1].min_bpm, 95);
  pbl_test_assert_eq(clusters[1].max_bpm, 95);
}

PBL_TEST(health_hr_chart, cluster_gap_at_threshold) {
  uint8_t bpm[] = {60, 60 + HEALTH_HR_CHART_CLUSTER_GAP_BPM};
  HealthHrChartCluster clusters[4];
  pbl_test_assert_eq(health_hr_chart_cluster(bpm, 2, clusters, 4), 1);
}

PBL_TEST(health_hr_chart, cluster_two_ranges) {
  uint8_t bpm[] = {104, 70, 106, 74, 72};
  HealthHrChartCluster clusters[4];
  pbl_test_assert_eq(health_hr_chart_cluster(bpm, 5, clusters, 4), 2);
  pbl_test_assert_eq(clusters[0].min_bpm, 70);
  pbl_test_assert_eq(clusters[0].max_bpm, 74);
  pbl_test_assert_eq(clusters[1].min_bpm, 104);
  pbl_test_assert_eq(clusters[1].max_bpm, 106);
}

PBL_TEST(health_hr_chart, cluster_dense_ramp) {
  // A workout ramp is one range however wide, as long as readings are close together
  uint8_t bpm[30];
  for (int i = 0; i < 30; i++) {
    bpm[i] = 150 - (i * 2);
  }
  HealthHrChartCluster clusters[4];
  pbl_test_assert_eq(health_hr_chart_cluster(bpm, 30, clusters, 4), 1);
  pbl_test_assert_eq(clusters[0].min_bpm, 92);
  pbl_test_assert_eq(clusters[0].max_bpm, 150);
}

PBL_TEST(health_hr_chart, cluster_max_clusters) {
  uint8_t bpm[] = {50, 70, 90, 110};
  HealthHrChartCluster clusters[2];
  pbl_test_assert_eq(health_hr_chart_cluster(bpm, 4, clusters, 2), 2);
  pbl_test_assert_eq(clusters[1].min_bpm, 70);
}
