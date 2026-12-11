---
status: IMPLEMENTATION_GATE_OPEN
task: 261204-pi7
recorded: 2026-12-05
ruled: 2026-12-08
opened: 2026-12-11
---

# Owner Approval Gate — 261204-pi7 Architecture Audit & Surgical Replan

## Gate OPENED (2026-12-11) — both opening conditions satisfied

Per the owner's EXECUTION AND VERIFICATION order (verbatim in 261208-i0x-RULINGS-VERBATIM.md)
and the Codex review's gate consequence (261204-pi7-CODEX-REVIEW.md):

1. **Independent review completed and recorded** — Codex run 2026-12-10, verdict
   CHANGES-REQUIRED with 5 validated findings (commit d07bab2); the reconciled execution
   scope answering all five is `04.1-05-PLAN.md` (rev 2), architecture-reviewed with
   VERIFICATION PASSED (`4.1-ARCHITECTURE-REVIEW.md`, phase directory).
2. **Unmodified-adapter CI baseline recorded** — run 48860238199 (workflow_dispatch on this
   branch @ 26077d0): OSX / Linux x86_64 / Windows Release lanes each 14/14 tests passed
   including the Dart native-port leg; dependency inputs recorded; evidence and the
   ref-equivalence decision in `04.1-05-SUMMARY.md` (phase directory). F-A5-01 closed.

Execution proceeds per 04.1-05-PLAN.md (CR-01 → CR-02 → D-37 codec → D-39 fence → final-head
gate → draft PR against develop; merge stays with the owner). The 2026-12-08 rulings remain
canonical for everything below.


STOP. Nothing below is implemented. Full evidence: SYNTHESIS.md (48-row ledger,
3 Blockers / 19 Warnings / 26 Info), the five A* audits, REVISED-PLAN.md. Pins:
GCS `26077d0` / develop `42c2140` / baseline `c56bc17` / swarm `b2cb9d6` / GDA `a131d66`.

## Axis 1 — Risk disposition (CR-01, CR-02, and the 19 warnings)

- **CR-01** fail-open permission gate (`RoomSession::Denied()`, gcs_room_session.cpp:81-89):
  inherited at baseline; fail-closed fix drafted in 4.1-REVIEW. Options: (a) authorize
  gap-closure plan now — behavior change, needs the owner ruling the brief requires for
  intentional behavior changes; (b) accept+track as known defect.
- **CR-02** leave/delete_scope never recompute derived joins (post-leave writes still
  succeed into auto-joined rooms; post-delete rooms become ungated): inherited; same options.
- Recommendation in REVISED-PLAN: both route into the corrected 4.1 close-out (see axis 4)
  as explicit, owner-authorized behavior changes with regression proofs — NOT silent fixes.

## Axis 2 — Payload/format rulings (D-37..D-40)

The 2026-11-04 amended rulings were **silently dropped** (A2/F-A2-01): the codec/fence/
kind work never entered any plan; the D-40(b) phase never entered the ROADMAP. Owner must
choose per ruling: **re-authorize** (schedule D-40(a) codec+fence in the corrected phase;
D-38 kind migration keeps its own plan + consumer matrix), **formally descope** (record it),
or **defer**. The D-32 freeze (C ABI, payload bytes, error strings, event order) held and
stays in force for behavior-preserving work; any further format change needs an explicit
owner ruling (F-A2-03 tripwire → Phase 4.4).

## Axis 3 — Storage/dependency ownership (A3)

Everything GCS compiles against is an **unpinned filesystem dependency** (GeniusSDK tree,
SuperGenius + thirdparty installs) — absent locally (F-SWARM-04 configure blocker); CI is
immune (downloads its own prebuilts). The one pinned dep (swarm @ b2cb9d6) contributes no
compiled code and carries a semantically diverged GcsGlobalDb mirror (F-SWARM-02). Owner
ruling needed: pin-or-bust policy for compiled-against deps (proposal in REVISED-PLAN
axis-3 section), GQHSM pin verdict is RETAIN b2cb9d6 (audit-clean, own merits).

## Axis 4 — Branch: correct-in-place vs preserve-and-replan

**RECOMMENDATION (owner decides): correct-in-place on gsd/phase-04.1-room-session-service.**
Grounds: 5 of 7 confirmed CR/WR defects are inherited-at-baseline and survive any replan;
the 04.1 extraction itself is evidence-verified sound (freeze held, tripwire clean, 12/12
lib suite); correct-in-place reaches the first executed adapter build (closing F-A5-01,
the only real gap) soonest. 04.1 change groups: 10 RETAIN · 1 RETAIN+REFACTOR
(gcs_room_session — kTopicNamespace becomes the single "gcs/chat/" home) · 1
RETAIN-with-amendment · 0 DISCARD.

## Sequencing after approval (from REVISED-PLAN; provisional)

4.1 close-out (corrected, with CR-01/CR-02 authorized changes + first executed adapter
build on CI) → 4.2 KEEP+RESHAPE → 4.3 KEEP+RESHAPE (Dart single-homing re-based on
native-computed capabilities) → 4.4 KEEP+RESHAPE (tripwire rehome). No new phase proposed
except the D-40(b) option on axis 2. Codex review: BLOCKED (fail-closed) — brief preserved
in CODEX-REVIEW.md for manual execution.

## Approval line

Owner marks each axis: APPROVE / APPROVE-WITH-CHANGES / REJECT, and states the D-37..40
per-ruling disposition. Implementation may not start until this file carries the owner's
ruling.

## Owner Rulings (2026-12-08)

Ruled 2026-12-08 on all four axes; recorded by quick task 261208-i0x; canonical full text
of record is ../261208-i0x-record-261204-pi7-owner-rulings-and-exec/261208-i0x-RULINGS-VERBATIM.md
(pre-written from the invoking command) — the axis headlines below are quoted from that
artifact, and WHERE ANY WORDING DIFFERS OR IS COMPRESSED, THE VERBATIM ARTIFACT GOVERNS.

- 1. Risk — APPROVE-WITH-CHANGES. CR-01 and CR-02 belong in the 04.1 close-out and are required before merge to develop.
- 2. Payload and format — APPROVE-WITH-CHANGES.
- 3. Storage and dependencies — APPROVE-WITH-CHANGES.
- 4. Branch — APPROVE. Correct 04.1 in place and target develop.

Gate consequence: implementation gate CLOSED per the owner's execution order —
"If the independent review or baseline cannot run, record the exact blocker and leave the implementation gate closed."
Codex review BLOCKED (re-probed firsthand 2026-12-08, evidence in 261204-pi7-CODEX-REVIEW.md);
CI baseline deliberately NOT triggered (its only consumer, the source changes, is gated
shut; a matrix run now would age before the gate can open — no-blind-runs doctrine).
Consequence: no source changes, no PR, no CI until Codex runs the preserved brief and
the baseline is then triggered; blockers recorded in 261208-i0x-SUMMARY.md.
