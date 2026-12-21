/*
 * Copyright Amazon.com Inc. or its affiliates. All Rights Reserved.
 * Copyright (c) 2025, 2026, Oracle and/or its affiliates. All rights reserved.
 * DO NOT ALTER OR REMOVE COPYRIGHT NOTICES OR THIS FILE HEADER.
 *
 * This code is free software; you can redistribute it and/or modify it
 * under the terms of the GNU General Public License version 2 only, as
 * published by the Free Software Foundation.
 *
 * This code is distributed in the hope that it will be useful, but WITHOUT
 * ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or
 * FITNESS FOR A PARTICULAR PURPOSE.  See the GNU General Public License
 * version 2 for more details (a copy is included in the LICENSE file that
 * accompanied this code).
 *
 * You should have received a copy of the GNU General Public License version
 * 2 along with this work; if not, write to the Free Software Foundation,
 * Inc., 51 Franklin St, Fifth Floor, Boston, MA 02110-1301 USA.
 *
 * Please contact Oracle, 500 Oracle Parkway, Redwood Shores, CA 94065 USA
 * or visit www.oracle.com if you need additional information or have any
 * questions.
 *
 */

#include "gc/shenandoah/mode/shenandoahGenerationalMode.hpp"
#include "gc/shenandoah/shenandoahAgeCensus.hpp"
#include "gc/shenandoah/shenandoahHeap.inline.hpp"
#include "memory/memoryReserver.hpp"
#include "runtime/os.hpp"

ShenandoahAgeTable::ShenandoahAgeTable() {
  clear();
}

void ShenandoahAgeTable::clear() {
  for (size_t i = 0; i < MAX_TABLE; i++) {
    _ages[i] = 0;
  }
}

bool ShenandoahAgeTable::is_clear() const {
  for (size_t i = 0; i < MAX_TABLE; i++) {
    if (_ages[i] != 0) {
      return false;
    }
  }
  return true;
}

void ShenandoahAgeTable::merge(const ShenandoahAgeTable* other) {
  // In-range ages are added directly.
  for (size_t i = 0; i <= MAX_AGE; i++) {
    _ages[i] += other->_ages[i];
  }
  // Out-range ages are saturated to the largest age.
  for (size_t i = MAX_AGE + 1; i < MAX_TABLE; i++) {
    _ages[MAX_AGE] += other->_ages[i];
  }
}

ShenandoahAgeCensus::ShenandoahAgeCensus()
  : ShenandoahAgeCensus(ShenandoahHeap::heap()->max_workers())
{
  assert(ShenandoahHeap::heap()->mode()->is_generational(), "Only in generational mode");
}

ShenandoahAgeCensus::ShenandoahAgeCensus(uint max_workers)
  : _max_workers(max_workers), _always_tenure(false)
{
  if (ShenandoahGenerationalMinTenuringAge > ShenandoahGenerationalMaxTenuringAge) {
    vm_exit_during_initialization(
      err_msg("ShenandoahGenerationalMinTenuringAge=%zu"
              " should be no more than ShenandoahGenerationalMaxTenuringAge=%zu",
              ShenandoahGenerationalMinTenuringAge, ShenandoahGenerationalMaxTenuringAge));
  }

  _tenuring_threshold = NEW_C_HEAP_ARRAY(uint, MAX_SNAPSHOTS, mtGC);

  size_t total_table_bytes = align_up(BYTES_PER_TABLE * (MAX_SNAPSHOTS + max_workers), os::vm_allocation_granularity());
  _rs_tables = MemoryReserver::reserve(total_table_bytes, os::vm_allocation_granularity(), os::vm_page_size(), mtGC);
  if (!_rs_tables.is_reserved()) {
    vm_exit_out_of_memory(total_table_bytes, OOM_MMAP_ERROR, "Cannot reserve age tables");
  }
  os::commit_memory_or_exit(_rs_tables.base(), _rs_tables.size(), !ExecMem, "Cannot commit age tables");

  for (uint i = 0; i < MAX_SNAPSHOTS; i++) {
    new (global_age_table(i)) ShenandoahAgeTable();
    _tenuring_threshold[i] = MAX_COHORTS;
  }
  for (uint i = 0; i < _max_workers; i++) {
    new (local_age_table(i)) ShenandoahAgeTable();
  }
  _epoch = MAX_SNAPSHOTS - 1;  // see prepare_for_census_update()
}

ShenandoahAgeCensus::~ShenandoahAgeCensus() {
  FREE_C_HEAP_ARRAY(_tenuring_threshold);
  MemoryReserver::release(_rs_tables);
}

void ShenandoahAgeCensus::add(uint obj_age, uint region_age, size_t size, uint worker_id) {
  assert(obj_age < MAX_COHORTS && region_age < MAX_COHORTS, "Should have been tenured");
  local_age_table(worker_id)->add(obj_age + region_age, size);
}

// Prepare for a new census update, by clearing appropriate global slots.
void ShenandoahAgeCensus::prepare_for_census_update() {
  assert(_epoch < MAX_SNAPSHOTS, "Out of bounds");
  if (++_epoch >= MAX_SNAPSHOTS) {
    _epoch=0;
  }
  global_age_table(_epoch)->clear();
}

// Update the census data from appropriate sources,
// and compute the new tenuring threshold.
void ShenandoahAgeCensus::update_census(size_t age0_pop) {
  prepare_for_census_update();
  assert(global_age_table(_epoch)->is_clear(), "Dirty decks");

  // Seed cohort 0 with population that may have been missed during
  // regular census.
  global_age_table(_epoch)->add(0u, age0_pop);

  // Merge data from local age tables into the global age table for the epoch,
  // clearing the local tables.
  for (uint i = 0; i < _max_workers; i++) {
    global_age_table(_epoch)->merge(local_age_table(i));
    local_age_table(i)->clear();   // clear for next census
  }

  update_tenuring_threshold();
}

size_t ShenandoahAgeCensus::get_tenurable_bytes(const uint tenuring_threshold) const {
  assert(_epoch < MAX_SNAPSHOTS, "Out of bounds");
  size_t total = 0;
  for (uint i = tenuring_threshold; i < MAX_COHORTS; i++) {
    total += global_age_table(_epoch)->_ages[i];
  }
  return total * HeapWordSize;
}

// Reset the epoch for the global age tables,
// clearing all history.
void ShenandoahAgeCensus::reset_global() {
  assert(_epoch < MAX_SNAPSHOTS, "Out of bounds");
  for (uint i = 0; i < MAX_SNAPSHOTS; i++) {
    global_age_table(i)->clear();
  }
  _epoch = MAX_SNAPSHOTS;
  assert(_epoch < MAX_SNAPSHOTS, "Error");
}

// Reset the local age tables, clearing any partial census.
void ShenandoahAgeCensus::reset_local() {
  for (uint i = 0; i < _max_workers; i++) {
    local_age_table(i)->clear();
  }
}

#ifndef PRODUCT
// Is global census information clear?
bool ShenandoahAgeCensus::is_clear_global() {
  assert(_epoch < MAX_SNAPSHOTS, "Out of bounds");
  for (uint i = 0; i < MAX_SNAPSHOTS; i++) {
    if (!global_age_table(i)->is_clear()) {
      return false;
    }
  }
  return true;
}

// Is local census information clear?
bool ShenandoahAgeCensus::is_clear_local() {
  for (uint i = 0; i < _max_workers; i++) {
    if (!local_age_table(i)->is_clear()) {
      return false;
    }
  }
  return true;
}
#endif // !PRODUCT

void ShenandoahAgeCensus::update_tenuring_threshold() {
  uint tt = compute_tenuring_threshold();
  assert(tt <= MAX_COHORTS, "Out of bounds");
  _tenuring_threshold[_epoch] = tt;

  print();
  log_info(gc, age)("New tenuring threshold %zu (min %zu, max %zu)",
    (uintx) _tenuring_threshold[_epoch], ShenandoahGenerationalMinTenuringAge, ShenandoahGenerationalMaxTenuringAge);
}

// Currently Shenandoah{Min,Max}TenuringAge have a floor of 1 because we
// aren't set up to promote age 0 objects.
uint ShenandoahAgeCensus::compute_tenuring_threshold() {
  // Dispose of the extremal cases early so the loop below
  // is less fragile.
  if (ShenandoahGenerationalMaxTenuringAge == ShenandoahGenerationalMinTenuringAge) {
    return ShenandoahGenerationalMaxTenuringAge; // Any value in [1,16]
  }
  assert(ShenandoahGenerationalMinTenuringAge < ShenandoahGenerationalMaxTenuringAge, "Error");

  // Starting with the oldest cohort with a non-trivial population
  // (as specified by ShenandoahGenerationalTenuringCohortPopulationThreshold) in the
  // previous epoch, and working down the cohorts by age, find the
  // oldest age that has a significant mortality rate (as specified by
  // ShenandoahGenerationalTenuringMortalityRateThreshold). We use this as
  // tenuring age to be used for the evacuation cycle to follow.
  // Results are clamped between user-specified min & max guardrails,
  // so we ignore any cohorts outside ShenandoahGenerational[Min,Max]Age.

  // Current and previous epoch in ring
  const uint cur_epoch = _epoch;
  const uint prev_epoch = cur_epoch > 0  ? cur_epoch - 1 : markWord::max_age;

  // Current and previous population vectors in ring
  const ShenandoahAgeTable* cur_pv = global_age_table(cur_epoch);
  const ShenandoahAgeTable* prev_pv = global_age_table(prev_epoch);
  uint upper_bound = ShenandoahGenerationalMaxTenuringAge;
  const uint prev_tt = previous_tenuring_threshold();
  if (ShenandoahGenerationalCensusIgnoreOlderCohorts && prev_tt > 0) {
     // We stay below the computed tenuring threshold for the last cycle,
     // ignoring the mortality rates of any older cohorts (which may see
     // higher mortality rates due to promotions).
     upper_bound = MIN2(upper_bound, prev_tt);
  }
  upper_bound = MIN2(upper_bound, markWord::max_age);

  const uint lower_bound = MAX2((uint)ShenandoahGenerationalMinTenuringAge, 1u);

  uint tenuring_threshold = upper_bound;
  for (uint i = upper_bound; i >= lower_bound; i--) {
    assert(i > 0, "Index (i-1) would underflow/wrap");
    assert(i <= markWord::max_age, "Index i would overflow");
    // Cohort of current age i
    const size_t cur_pop = cur_pv->_ages[i];
    const size_t prev_pop = prev_pv->_ages[i-1];
    const double mr = mortality_rate(prev_pop, cur_pop);
    if (prev_pop > ShenandoahGenerationalTenuringCohortPopulationThreshold &&
        mr > ShenandoahGenerationalTenuringMortalityRateThreshold) {
      // This is the oldest cohort that has high mortality.
      // We ignore any cohorts that had a very low population count, or
      // that have a lower mortality rate than we care to age in young; these
      // cohorts are considered eligible for tenuring when all older
      // cohorts are. We return the next higher age as the tenuring threshold
      // so that we do not prematurely promote objects of this age.
      assert(tenuring_threshold == i + 1 || tenuring_threshold == upper_bound, "Error");
      assert(tenuring_threshold >= lower_bound && tenuring_threshold <= upper_bound, "Error");
      return i + 1;
    }
    // Remember that we passed over this cohort, looking for younger cohorts
    // showing high mortality. We want to tenure cohorts of this age.
    tenuring_threshold = i;
  }
  assert(tenuring_threshold >= lower_bound && tenuring_threshold <= upper_bound, "Error");
  return tenuring_threshold;
}

// Mortality rate of a cohort, given its previous and current population
double ShenandoahAgeCensus::mortality_rate(size_t prev_pop, size_t cur_pop) {
  // The following also covers the case where both entries are 0
  if (prev_pop <= cur_pop) {
    // adjust for inaccurate censuses by finessing the
    // reappearance of dark matter as normal matter;
    // mortality rate is 0 if population remained the same
    // or increased.
    if (cur_pop > prev_pop) {
      log_trace(gc, age)
        (" (dark matter) Cohort population %10zu to %10zu",
        prev_pop*oopSize, cur_pop*oopSize);
    }
    return 0.0;
  }
  assert(prev_pop > 0 && prev_pop > cur_pop, "Error");
  return 1.0 - (((double)cur_pop)/((double)prev_pop));
}

void ShenandoahAgeCensus::print() {

  const LogTarget(Debug, gc, age) lt;
  if (!lt.is_enabled()) {
    return;
  }

  LogStream ls(lt);

  // Print the population vector for the current epoch, and
  // for the previous epoch, as well as the computed mortality
  // ratio for each extant cohort.
  const uint cur_epoch = _epoch;
  const uint prev_epoch = cur_epoch > 0 ? cur_epoch - 1: markWord::max_age;

  const ShenandoahAgeTable* cur_pv = global_age_table(cur_epoch);
  const ShenandoahAgeTable* prev_pv = global_age_table(prev_epoch);

  const uint tt = tenuring_threshold();

  for (uint i = 1; i < MAX_COHORTS; i++) {
    const size_t prev_pop = prev_pv->_ages[i-1];  // (i-1) OK because i >= 1
    const size_t cur_pop  = cur_pv->_ages[i];
    const double mr = mortality_rate(prev_pop, cur_pop);
    // Suppress printing when everything is zero
    if (prev_pop + cur_pop > 0) {
      ls.print_cr(" - age %3u: prev %10zu bytes, curr %10zu bytes, mortality %.2f ",
         i, prev_pop * oopSize, cur_pop * oopSize, mr);
    }
    if (i == tt) {
      // Underline the cohort for tenuring threshold (if < MAX_COHORTS)
      ls.print_cr("----------------------------------------------------------------------------");
    }
  }
}
