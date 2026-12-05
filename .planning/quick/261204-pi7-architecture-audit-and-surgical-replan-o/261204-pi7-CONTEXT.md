# Quick Task 261204-pi7: GCS Architecture Audit & Surgical Replan — Context

**Gathered:** 2026-12-04
**Status:** Ready for planning (owner-supplied brief; discussion pre-empted by the brief's explicit constraints)

## Task Boundary

Architecture audit and replan of the Genius Cognitive System app architecture on
`gsd/phase-04.1-room-session-service`. Covers GCS, its exact GNUS-NEO-SWARM pin,
GCS Chat, and app consumers. **Audit and planning ONLY — hard owner-approval gate:
no production code, tests, schemas, templates, build/CI files, or submodule pins
may be edited; no executor, rebase, cherry-pick, push, merge, or PR-state change.
This overrides any automatic execute step in --full.**

## Pinned Sources (recorded 2026-12-04; refs have NOT moved since the brief)

| Pin | Value |
|---|---|
| GCS HEAD (audit branch) | `26077d069443afc78d04941a445cba78639ce3a6` |
| origin/develop (local == remote) | `42c214099e472351573d0d9b13db3707b1f8bc7d` |
| merge-base(HEAD, develop) | `42c2140` (branch strictly ahead post-merge) |
| Phase 04.1 behavior baseline | `c56bc17295f0acda97d4997c30818dcacb9d9f5c` |
| GNUS-NEO-SWARM pin / checkout | `b2cb9d6f30c91eb3ff8f4059f52d893a7009bbd3` @ `gsd/quick-remove-gqhsm` (clean) |
| GeniusDevAgent | `a131d6686f9472a53202e606e962e1d8ed2aa63f` @ main |
| skill architecture-memory | sha12 `0327f5ba963f` (~/.claude/skills) |
| skill architecture-review | sha12 `f1227df47800` |
| skill gsd-consistency-review | sha12 `12072221f3e6` |
| skill codex-review | sha12 `82c72ea299db` |

Attribution rule: Phase 04.1 changes attributed via develop-diff; inherited
architecture read from the rest of the repository. GQHSM gitlink change
(4371205→b2cb9d6) classified on its own merits.

## Implementation Decisions (locked by owner brief)

- Doctrine transferred from Boss: one C++ owner per business rule; clients display
  authoritative facts; tests through real boundaries; independent review before
  execution. Boss 23.1/23.2/23.3 docs are input (locate actual paths during audit;
  `apps/genius-ai-boss/.planning/` layout may use workstreams). Superseded PRs #63/#64
  are historical evidence only.
- Preserve: GCS decentralized peer architecture; generated native FFI; existing C ABI,
  payload bytes, error strings, event ordering in behavior-preserving work. Boss
  OpenAPI rule governs Boss only.
- Five audit domains: (1) room/membership ownership incl. CR-01/CR-02/WR-01..05
  re-review vs current source; (2) native contracts & FFI boundary incl. D-31/32,
  D-37..40 reconciliation; (3) GNUS-NEO-SWARM & GeniusSDK ownership/symbols;
  (4) apps & shared scaffold (GCS Chat cubits, GeniusTube PR #20, GeniusFunding,
  Boss GCS wiring if real); (5) verification & enforcement inventory.
- Deliverables: draft audit + revised plan with repo/SHA/file/line evidence;
  dependency diagrams (current + proposed); ownership matrix; ABI/wire inventory;
  app/pin impact matrix; finding disposition ledger (severity, root cause, owners,
  smallest correction, regression proof, blocked integration); named test baseline;
  RETAIN/REFACTOR/REHOME/DISCARD classification per Phase 04.1 change; branch
  correct-in-place vs preserve-and-replan recommendation (owner decides).
- Roadmap reconciliation starting from existing Phases 4.1–4.4; new phase only for a
  proven compatibility/security gate; moderation, GCS Bot, discovery dependencies;
  durable-identity vs fresh-snapshot recovery classification.
- Independent Codex reviewer (fresh, read-only) over the same pins; record verdict,
  unresolved findings, reviewed digest. Fail closed (record BLOCKED) if Codex
  cannot run.

## Claude's Discretion

Sequencing of audit agents, artifact file layout inside this quick directory, and
evidence-gathering order. Nothing else — every behavioral/planning decision goes to
the owner gate.
