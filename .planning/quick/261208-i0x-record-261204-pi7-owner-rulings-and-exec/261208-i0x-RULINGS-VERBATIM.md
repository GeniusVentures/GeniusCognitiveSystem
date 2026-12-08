---
provenance: Verbatim copy of the OWNER RULINGS and EXECUTION AND VERIFICATION
  sections from the owner's /gsd-quick --full invocation of 2026-12-08
  (quick task 261208-i0x). This file is the canonical record; OWNER-GATE.md
  and all reconciled planning docs defer to it where wording differs.
recorded: 2026-12-08
---

# OWNER RULINGS (verbatim)

1. Risk — APPROVE-WITH-CHANGES. CR-01 and CR-02 belong in the 04.1 close-out and are required before merge to develop.
   - CR-01: Fail closed on a roster-read error for send, create, and update. Use the existing denial response and preserve the existing behavior for a successful read of an empty roster. Add regression coverage for both cases.
   - CR-02: Recompute derived joins after successful leave and when scope deletion takes effect, including deletion completed through approval. Recompute before publishing the adapter's follow-up updates. Preserve the relative order of existing adapter events and append RoomList after them. Record that added event as the explicit D-32 exception. Exercise leave, immediate deletion, and approval-completed deletion through the real adapter. Prove affected auto-joined rooms disappear and subsequent sends fail without restarting.
   - Track the other warnings in the affected phases. Schedule WR-05 receive gating in 4.2 after CR-02, before moderation or bot work that relies on access revocation.

2. Payload and format — APPROVE-WITH-CHANGES.
   - D-37 RE-AUTHORIZE. Land the RoomSession codec in 04.1 and schedule the remaining per-domain codecs in 4.4 before the enforcement gate. Keep protobuf translation at the codec boundary and protobuf types out of the RoomSession domain API. Verify payload bytes, event order, and generated FFI bindings, accounting for the explicitly approved CR-02 event.
   - D-38 DEFER. Keep the existing proto oneof. Record the FNV-1a event-kind migration in the roadmap backlog with a consumer matrix and compatibility plan required before it resumes.
   - D-39 RE-AUTHORIZE. Land the compiler-enforced lib-to-FFI include fence in 04.1. Include a negative compile check proving a gcs_core translation unit cannot resolve the FFI header through the target's include paths.
   - D-40(a) RE-AUTHORIZE the missing codec and fence work. Retain the completed handoff. Keep the codec and fence changes reviewable on their own.
   - D-40(b) FORMALLY DESCOPE the inserted phase. Schedule the remaining codecs in 4.4 and carry the event-kind migration as deferred under D-38.
   - Keep D-32 in force for all other work. Preserve the decentralized peer architecture, generated native FFI, C ABI, existing payload bytes, error strings, and event order.

3. Storage and dependencies — APPROVE-WITH-CHANGES. Record the exact GeniusSDK, SuperGenius, and third-party inputs resolved by the successful baseline CI run. Schedule enforceable immutable source pins or verified artifact digests for merge and release builds in 4.2. Retain the GNUS-NEO-SWARM gitlink at b2cb9d6, which carries the GQHSM removal. Track the divergent GcsGlobalDb mirror as separate Swarm maintainer work, with consumer verification before removal.

4. Branch — APPROVE. Correct 04.1 in place and target develop. Retain the RoomSession extraction. Schedule the canonical-payload tripwire in 4.4. Resolve the 4.3 plan conflict in favor of C++ computing capabilities and Dart rendering them, including native creator-only immunity under D-03. If that requires additive payload fields, bring back a narrowly scoped compatibility proposal for owner approval.

# EXECUTION AND VERIFICATION (verbatim)

Before changing source, run the independent read-only Codex review from CODEX-REVIEW.md and record the verdict against the reviewed revisions. Use CI's dependency setup to build and run the unmodified audited adapter as the baseline. If the current branch head differs, record the relevant differences before deciding which ref supplies baseline evidence. Use the repo's allowed CI trigger and follow the no-blind-reruns rule. If the independent review or baseline cannot run, record the exact blocker and leave the implementation gate closed.

After the baseline, make the authorized 04.1 changes in small commits. Execute the room-session suite, both existing adapter delegation cases, the new CR-01 and CR-02 regressions, the FFI SDK and cold-boot suites, and the Flutter native-port smoke test against the freshly built library. Confirm the native-port test actually ran. List the known multinode and Windows Dart exclusions by test and lane, and report actual passes, failures, and skips. Repeat the required checks on the final PR head.

Complete repo-required reviews and prepare the PR against develop. Report the PR, exact commit and CI run links, dependency versions or digests, independent review verdict, and any remaining blockers. Leave the merge for owner review. Stop at the 04.1 close-out. Update the plans for 4.2–4.4 without starting implementation of those phases.
