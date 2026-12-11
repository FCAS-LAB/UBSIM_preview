#!/usr/bin/env bash
set -u
cd /aligned
: > /aligned/moe_canonical_profile_matrix.log
for op in dispatch combine; do
  for tq in 20 500 10000; do
    case "$tq" in 20) sync=10000;; 500) sync=250000;; 10000) sync=5000000;; esac
    for h in 4 8 16; do
      tag="r50_tq${tq}_moe_${op}_h${h}"
      pdir="/aligned/canonical_profiles/${tag}"
      mkdir -p "$pdir"
      echo "CASE_BEGIN $tag" | tee -a /aligned/moe_canonical_profile_matrix.log
      if [ "$op" = dispatch ]; then
        buildenv="MOE_DISPATCH_BUILD_ROOT=/aligned/build_dispatch_r50"
        runner=run_ubsim_tq_scale.py
      else
        buildenv="MOE_COMBINE_BUILD_ROOT=/aligned/build_combine_r50"
        runner=run_ubsim_tq_combine_scale.py
      fi
      env LD_PRELOAD=/profiler.so UBSIM_ZMQ_PROFILE_DIR="$pdir" UBSIM_BASELINE=/workspace UBSIM_RUNTIME=/workspace UBSIM_GEM5_BINARY=/comm/gem5/gem5.opt UBSIM_GEM5_CONFIG=/workspace/sims/gem5_adapter/run_ubsim_se.py UBSIM_NS3_BINARY=/comm/UBSIM-clean/sims/ns-3-ub_phase_delivery_work/build/scratch/ns3.44-ub-ubsim-host-default MOE_ROUNDS=50 MOE_EVENT_ALIAS_VADDR=0x7c000000 UBSIM_H16_PAGE_ARGS=0 $buildenv UBSIM_SYNC_INTERVAL_PS=$sync python3 $runner --hosts $h > /aligned/moe_canonical_profile_${tag}.json 2>&1
      rc=$?
      echo "CASE_END $tag rc=$rc" | tee -a /aligned/moe_canonical_profile_matrix.log
      if [ $rc -ne 0 ]; then echo "FAILED $tag" | tee -a /aligned/moe_canonical_profile_matrix.log; fi
    done
  done
done
chown -R 1014:1014 /aligned/canonical_profiles /aligned/moe_canonical_profile_*.json /aligned/moe_canonical_profile_matrix.log 2>/dev/null || true

