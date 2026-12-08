# Quick Task 261208-i0x: Record pi7 Owner Rulings + 04.1 Close-out — Context

**Gathered:** 2026-12-08
**Status:** Ready for planning — with the implementation gate CLOSED (see Gate Status)

## Task Boundary

Record the owner's rulings for audit 261204-pi7 into its OWNER-GATE.md (verbatim),
reconcile ROADMAP, STATE, and the affected 4.2–4.4 phase planning docs, and record
the execution blockers. Then execute the authorized Phase 04.1 close-out — CORRECTLY
GATED (see below). Branch: gsd/phase-04.1-room-session-service; PR base: develop.

## Pin Reconciliation (2026-12-08, firsthand)

| Ref | Audit pin | Now | Drift |
|---|---|---|---|
| Branch HEAD | 26077d0 | `0c31546` | +1 commit = the audit docs commit only (12 files, all .planning/quick/) — zero source drift; 26077d0 remains the valid baseline ref |
| origin/develop | 42c2140 | `42c2140` (local == remote) | none |
| baseline | c56bc17 | unchanged | none |
| GNUS-NEO-SWARM | b2cb9d6 | unchanged, clean | none |

## GATE STATUS: IMPLEMENTATION CLOSED

Owner's execution order: independent Codex review → CI baseline of the unmodified
audited adapter → source changes. "If the independent review or baseline cannot run,
record the exact blocker and leave the implementation gate closed."

- **Codex review: BLOCKED** — re-probed firsthand 2026-12-08: `command -v codex`
  → not found; no `~/.codex/config.toml`. Same result as the 2026-12-05 probe.
- **CI baseline: deliberately NOT triggered** — its only consumer (the source
  changes) is gated shut; a matrix run now would age before the gate can open.
  No-blind-reruns/runner-cost doctrine applies.
- **Consequence:** NO source changes, NO PR, NO CI in this run. Docs work only:
  rulings recorded verbatim, planning docs reconciled, blockers recorded. The
  close-out resumes as its own effort once Codex runs the preserved brief
  (261204-pi7-CODEX-REVIEW.md) and the baseline is then triggered.

## Implementation Decisions (locked — owner rulings, record VERBATIM)

The four rulings and their sub-clauses are recorded verbatim in the invoking brief
(Axis 1 Risk APPROVE-WITH-CHANGES: CR-01 fail-closed on roster-read error for
send/create/update with existing denial response, empty-roster-success behavior
preserved, regressions for both; CR-02 recompute derived joins after successful
leave and on scope-deletion effect incl. approval-completed, recompute before
adapter follow-up publishes, existing event order preserved with RoomList
appended as the recorded D-32 exception, adapter-level regression incl. no-restart
proofs; WR-05 scheduled in 4.2 after CR-02. Axis 2 Payload APPROVE-WITH-CHANGES:
D-37 RE-AUTHORIZE (RoomSession codec in 04.1, remaining codecs 4.4, proto types
out of domain API), D-38 DEFER (FNV-1a kind migration to backlog with consumer
matrix + compat plan), D-39 RE-AUTHORIZE (include fence + negative compile
check), D-40(a) RE-AUTHORIZE, D-40(b) FORMALLY DESCOPE, D-32 in force. Axis 3
Storage APPROVE-WITH-CHANGES: record CI-resolved dep inputs, pins/digests
enforcement in 4.2, RETAIN swarm b2cb9d6, GcsGlobalDb mirror = separate Swarm
maintainer work. Axis 4 Branch APPROVE: correct in place, target develop, retain
extraction, tripwire in 4.4, 4.3 resolved C++-computes/Dart-renders incl.
D-03 native creator-only immunity, additive fields need a narrow owner proposal.)

Docs-reconciliation consequences authorized NOW (no source): OWNER-GATE.md
rulings section; ROADMAP: D-40(b) descope note, D-38 backlog entry, WR-05 into
4.2 scope, 4.3 resolution note, 4.4 gains remaining codecs + tripwire; STATE.md
status line; affected phase plan headers annotated (not rewritten).

## Claude's Discretion

Artifact layout in the quick dir; commit granularity of docs changes. Nothing else.
