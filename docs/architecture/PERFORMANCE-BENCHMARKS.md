# Performance Benchmarks: Evidence and Protocol

**Reviewed October 9, 2026.** **No certified production benchmark table is published in this document.** NEO-SWARM has benchmark runners and test code, but this review did not reproduce their outputs on an identified set of devices. Do not turn model size targets, synthetic TFLOPS pricing estimates, test-file names or a successful software build into measured inference claims.

## What must be measured

| Category | Required report | Why it matters |
| --- | --- | --- |
| Expert/model artifact | Exact model and tokenizer SHA, base model, distillation corpus version, weight bytes (disk), quantization/adapter format, context length | '200–300 MB' must identify whether it is on-disk weights, memory-mapped footprint or active RAM. |
| Quality | Public benchmark suite/version, sample count, contamination check, exact prompts, task success, baseline model, repeated confidence bounds | Smaller experts must solve assigned tasks, not just fit in memory. |
| Inference speed | Prefill tokens/s, decode tokens/s, time-to-first-token, p50/p95 latency, batching, input/output tokens, warm/cold runs | Throughput is not peak FLOPs and latency can dominate UX. |
| Device fit | Hardware model, OS, runtime/driver, RAM peak/resident, CPU/GPU utilization, energy/power if measured, throttling | Older phones need measured RAM and sustained performance, not assumptions. |
| Routing | Number of external experts used (0–3 only as planning expectation), router precision/recall, selection overhead, fallbacks, total success | A route to the wrong expert can cost more or return a worse answer. |
| Memory | Provenance/retention tests, opt-in scope, write/read latency, forgetting and authorization checks | Storing a fact is not proof of safe governed GAML. |
| Distributed execution | Worker count, geography, payload size, network overhead, retries, total job time, signed job receipts, failure rate | Distributed throughput is not single-device throughput multiplied by node count. |
| Integrity | Hardware pairs/vendors, kernel manifests, input seeds, determinism class, drift bands, false-positive/false-negative rates | Float hashes across GPUs cannot be assumed equal. EIS is still a draft. |
| Economics | Current provider invoices, equipment/power assumptions, GNUS/USD quote timing, actual funded work, network/ops costs, workload match | Hourly ELM design rate and old TFLOPS/$ examples are **not** customer production bills. |

## Required baseline matrix

Collect comparable local/private and network runs for a **single model** and the **smallest effective specialist set**, then compare against an ordinary non-routed baseline using the same task set. Include at least one commodity laptop/desktop CPU, one consumer GPU, one relevant mobile device if supported, and a heterogeneous multi-node configuration. State **unsupported** rather than assuming deployment on iPhone 7 or every console.

### Resident coverage and reasoning budgets

[Research #39](https://github.com/GeniusVentures/GeniusCognitiveSystem/issues/39) compares the [TURF selection and EGGROLL reward](eggroll-swarm-retraining.md) with individual ranking and greedy coverage. Split task sources into training, selection and untouched evaluation sets. Freeze the resident set and router before the final replay. Compare selection methods with the same router and compare rewards with matched seeds and evaluation budgets.

For each heterogeneous device, enforce 500 MFLOPs and 1 GB total. Plan for one to three 200–300 MB ELMs and about 100 MB for inference and KV caching. Include runtime overhead and peak scratch space. Adjust allocations only for measured gains within both limits.

Report the share of tasks at least one resident solves and the share the router actually solves. For single-expert routes, count cases where another resident could have corrected a miss. Score joint execution separately because several experts together may solve cases each fails alone.

[Research #40](https://github.com/GeniusVentures/GeniusCognitiveSystem/issues/40) compares eligible GQHSM operations, one local expert, extra reasoning, two or three experts and permitted remote escalation on matched cases. Preserve mandatory verification. Set quality floors and regression margins by domain in advance. Report verified success, critical errors, abstentions, p95 latency, compute, peak memory and network traffic by device class, with paired confidence intervals for changes in success. Choose the cheapest qualifying route only when measurements support the saving.

## Reproducible result record

```yaml
benchmark_id: REQUIRED
run_utc: REQUIRED
repo_and_commit: REQUIRED
model_artifact_sha256: REQUIRED
hardware_os_driver_runtime: REQUIRED
task_suite_and_version: REQUIRED
sample_count: REQUIRED
precision_quantization_context_batch: REQUIRED
memory_ram_peak_bytes: REQUIRED
time_to_first_token_ms_p50_p95: REQUIRED
decode_tokens_per_second: REQUIRED
task_success_and_baseline: REQUIRED
distributed_topology_and_bytes: OPTIONAL
eis_kernel_manifest_and_drift: NOT_MEASURED
end_to_end_cost_usd: NOT_MEASURED
raw_logs_and_reproduction_command: REQUIRED
```

## Conformal prediction and curiosity-driven active distillation

**Proposed protocol.** These are pilot settings. No measured benefit is claimed.

### Routing coverage and cost

Freeze the [router](model-and-router.md) and choose the target coverage before calibration. Keep calibration, development and audit examples separate by source family. Compare single-expert routing, fixed fan-out and conformal routing on the same requests. Record raw counts and uncertainty intervals for each supported task group.

| Measure | Report |
| --- | --- |
| Set coverage | Fraction of all labeled requests whose original set includes the verified primary expert. Count empty sets as misses. |
| Effective routing | Fraction that actually reached the verified expert after policy and budget limits. Report abstentions, clarifications and incorrect singleton decisions separately. |
| Work per request | Mean and tail set size, actual expert calls, latency, peak memory and compute at matched coverage and task quality. |

At a 95% target, 16 calibration cases require rank 17, so the conservative set contains every label. A small smoke test cannot establish useful routing efficiency. Report the calibration sample count, label vocabulary, threshold, model version and evidence of distribution drift.

### Matched technical QA trial

Follow the [active distillation procedure](cognitive-evolution-control.md). Freeze a pool of at least 64 eligible questions. Compare 12 ranked plus 4 exploratory selections with 16 uniform selections from the same pool. Record overlap. Use the same teacher mix, spend ceiling, example count, token budget, training steps and historical replay. Report both logical cost per group and actual spend after cache reuse.

Score the unchanged parent and both independently reloaded SGFP4 candidates on 32 new target cases and 32 separate retention cases. Publish raw scores, paired wins, losses and ties, rejected examples, teacher calls, tokens, cost, training time and package hashes. Verify an offline replay with teacher access disabled. Report native device results separately from reference decoding.

Recommend a larger repeat only if the active candidate beats both comparisons on target cases, retains at least the parent's retention score and passes quality, cost and device checks. Treat ties and reduced samples as inconclusive. Preserve negative results. The [EGGROLL evaluation](eggroll-swarm-retraining.md) governs any later fitness experiment.

## Embedding-guided distillation and TURF benchmark

**Proposed comparison.** Run one technical QA round from a shared, accepted trainable parent. Freeze at least 64 eligible student questions and a separate training reference index. Keep source families disjoint from calibration and final tests. Use [the same selection constraints](cognitive-evolution-control.md#embedding-guided-distillation-and-turf-optimization) in all three groups. Include four common random exploration questions in each batch of 16 and allow at most four questions per source family.

| Group | Select the other 12 questions | What the comparison tests |
| --- | --- | --- |
| A | Original curiosity ranking | Baseline on the fresh pool |
| B | Curiosity ranking with embedding novelty | B against A isolates the novelty signal |
| C | TURF optimization over verified gaps | C against B tests complementary batch selection |

Freeze teacher allocation, cost ceilings, token limits, accepted example counts, trainer, steps, seeds, historical replay and SGFP4 settings. Use independent copies of the parent. Record question overlap, reference index hit rate, rejected examples, reach and repeat coverage before and after verification. Confirm that a cache-only replay makes no teacher calls.

Score the unchanged parent and all three independently reloaded candidates on **32 fresh target cases and 32 separate retention cases**. Report paired wins, losses and ties for each comparison. Compute net learning as target cases gained minus previously correct cases lost relative to the parent. Divide that gain separately by logical teacher dollars and training hours. Mark zero denominators unavailable. Charge shared answers at the same reference rate per group and report actual shared spend once. Include indexing, selection, validation and export in end-to-end time.

Recommend a larger TURF trial only if C beats the parent, A and B on target count, preserves parent retention, improves at least one efficiency measure over B without reducing the other, and passes budget and quality checks. Report a B-only win separately. Treat ties, shortfalls and missing measurements as inconclusive. Report native device fit separately from reference decoding. These pilot criteria establish no measured savings or automatic promotion.

## Evidence status

- [NEO-SWARM C++ inference and router tests](https://github.com/GeniusVentures/GNUS-NEO-SWARM/tree/43712056734fc41bccc74fe3f9cd7db8767cb32e/test) are **code evidence**, not verified published measurements.
- [NEO-SWARM Python POC benchmark and distillation tests](https://github.com/GeniusVentures/GNUS-NEO-SWARM/tree/43712056734fc41bccc74fe3f9cd7db8767cb32e/gnus-poc/tests) provide a starting point for reproducible runs.
- [EIS determinism classes](execution-integrity-system.md) describe how cross-hardware comparison *should* work, not test results.
- Historical GNUS comparison numbers have been labeled illustrative in [Pricing Methodology](https://docs.gnus.ai/about-gnus.ai/features-and-benefits/pricing-methodology/).

**Publish condition:** Attach actual logs, versioned scripts and model/data licensing notes, then fill this page with clearly dated results. Until then, do not claim a measured 90% saving, a 99% SLA, 200–300 MB operational models, or iPhone 7 throughput.
