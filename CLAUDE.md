# Explicit Instructions

Constraints,

- Separation of concerns: domain (services/) · persistence (models.py, alembic/) · presentation (templates, static/) · routing (pocket/, app.py). Name the one concern of the file you edit.
- Encapsulation: public contracts only; read another module's tables and caches through its functions.
- Cohesion / coupling: one rule change touches one module.
- DRY: grep before writing logic; one home per rule, threshold, format or schema fact. Do not abstract coincidental similarity.
- KISS / YAGNI: simplest working shape; function over class; no speculative hooks, flags or frameworks.
- Single responsibility: if you describe it with "and", split it. Names say intent; comments say why.
- Depend on contracts: domain code takes and returns plain values; never imports Flask, request or templates.
- Composition over inheritance · open/closed only where change has happened twice · Demeter (no a.b.c.d) · fail fast (validate at edges, never swallow errors) · optimize for deletion · boring tech.
  

The hard invariants (never violate):

10. One owning module per domain — each business domain's logic (pricing, valuation, pedigree reading, sharing, imports, analytics…) lives in one module with its rules doc; everyone else calls it. Pricing: services/pricing/ + docs/PRICING_RULES.md. Consolidate a scattered domain before adding to it. Extend the domain's existing module; create a new one only when you can say why the old one cannot own it. A new rule goes in its domain's owner, not in the first feature that needs it; a function-level import to dodge a cycle means the logic is in the wrong module.

11. Never duplicate logic — second use of existing logic: (1) move it to a shared module, (2) switch the original caller, tests green, no behaviour change, (3) then build the new use. First grep for the expression (the arithmetic, the format string, the threshold) and list every copy; the move switches them all or the commit names each one left and why. A new helper beside old copies is one more duplicate. The move keeps each caller's exact results (guards, rounding, clamps); any behaviour change is its own commit. Same for schemas (one fact, one column) and UX (one partial per repeated piece).

12. No business logic in rendering — templates, JS, routes and view builders only display values; they never compute prices, rules or classifications. Arithmetic or rules on business data there is a bug; move it to the owning module. Who sees a value is decided in Python, not by a template if.

How to work:

- Refactor first, then change: a behaviour-preserving refactor with tests green (plus an output dump for pricing-sized domains), then the change. Never both in one unverifiable diff.
- Gates, not promises. A prompted "never" alone does not protect the SoT; a rule that matters is enforced by CI or a hook.

## C++ Engineering Constraints

These are design constraints, not a checklist.

The **GNUS C++ Coding Standards are authoritative** for C++ syntax, naming, layout, language use, class design, error handling, file layout, includes, platform abstraction, and tooling. Do not override them with a general design principle or a local preference.

When two design principles conflict, choose the option that creates the lowest future cost **in this repository** while preserving correctness, clarity, and the existing architecture.

### Core rule: refactor first, then change behavior

When existing structure prevents a clean change:

1. Make the smallest behavior-preserving refactor needed.
2. Run the relevant tests and verification.
3. Only then change behavior.

Do not mix a structural rewrite and a behavioral change into one diff when they can be separated.

A refactor must preserve observable behavior, including error results, ordering, rounding, limits, ownership, lifetime, serialization, protocol behavior, and thread-safety.

---

### Design principles

1. **Separation of concerns**  
   Give each module one kind of work. Keep domain rules, persistence, networking, protocol handling, platform integration, serialization, UI/API adaptation, and infrastructure separate where practical.

2. **Encapsulation and information hiding**  
   Expose the smallest complete public interface. Hide storage, caches, internal containers, implementation types, synchronization, and other details behind that interface.

3. **High cohesion, loose coupling**  
   Code that changes for the same reason belongs together. Independent parts communicate through narrow, explicit contracts.

4. **DRY means one source of truth**  
   Keep one authoritative representation of each rule, formula, threshold, protocol constant, schema fact, encoding rule, or other piece of knowledge.  
   Do not abstract code merely because two blocks look similar.

5. **KISS**  
   Prefer the simplest design that fully solves the current problem. Avoid extra layers, indirection, factories, wrappers, templates, or abstractions unless they remove real duplication or isolate a real dependency.

6. **Single responsibility**  
   A class, module, or function should have one clear reason to change. If its purpose requires unrelated responsibilities joined by "and", split them.

7. **Depend on contracts, not implementation details**  
   Higher-level policy must not reach through another component's internals. Use the existing public interface or introduce the smallest suitable interface when a real boundary exists.

8. **YAGNI**  
   Do not add speculative features, extension points, configuration flags, abstractions, or "future use" APIs without a current requirement.

9. **Composition over implementation inheritance**  
   Prefer composition when combining behavior. Use inheritance where the relationship is genuinely "is-a" or where an abstract interface defines the required contract.

10. **Open/Closed, with evidence**  
    Do not create extension frameworks in anticipation of change. Introduce an extension boundary when repeated real changes show that a stable boundary exists.

11. **Law of Demeter**  
    Do not reach through chains of objects to manipulate distant internals. Use named intermediate values and the owning object's public contract.

12. **Fail early and explicitly**  
    Validate input and invariants at boundaries. Return errors through the project's established error mechanism. Never silently swallow failures.

13. **Make invalid states hard to represent**  
    Use types, scoped enums, constructors/factories, ownership types, and validation to prevent invalid combinations where doing so keeps the code simpler and clearer.

14. **Optimize for deletion**  
    Prefer code that can later be removed without affecting unrelated components. Avoid hidden dependencies and unnecessary framework code.

---

## Hard invariants

### 1. One owning module per domain rule

Every domain rule must have one clear owner.

Examples include:

- pricing and valuation
- consensus and quorum rules
- peer selection
- transaction validation
- serialization and wire formats
- trust and reputation
- token/accounting rules
- scheduling and assignment
- protocol limits and thresholds

Before adding a rule, find its existing owner.

If the rule already exists elsewhere, extend that owner rather than adding another implementation beside it.

If related logic is scattered, consolidate it before extending it where doing so can be done safely and independently.

Creating a new module requires a clear reason why the existing owner cannot own the rule.

A local include, helper, callback, global, or dependency inversion used only to avoid an architectural cycle usually means the responsibility is in the wrong place. Fix the ownership rather than hiding the cycle.

---

### 2. Never duplicate domain knowledge

Before writing new business or protocol logic, search the repository for:

- the formula
- constant or threshold
- enum or classification
- validation rule
- serialization rule
- format string
- state transition
- retry/backoff rule
- error mapping
- protocol field
- equivalent helper

On the second real use of the same knowledge:

1. move the existing implementation to its proper owner;
2. switch existing callers to it;
3. verify behavior is unchanged;
4. then add the new caller.

Do not create a shared helper while leaving old copies behind.

When consolidating logic, preserve all existing behavior: guards, integer semantics, precision, rounding, overflow handling, ordering, limits, error values, and side effects.

A behavior change belongs in a separate change.

---

### 3. No domain logic in adapters or presentation layers

API handlers, RPC adapters, CLI code, UI/view code, serializers, transport handlers, and other boundary code should translate data and delegate work.

They must not independently implement domain rules such as pricing, validation, classification, consensus decisions, ownership rules, or protocol policy.

Compute domain results in the owning C++ module and pass the result outward.

---

### 4. Ownership and lifetime must be explicit

Use RAII.

Prefer stack allocation.

Use `std::unique_ptr` for exclusive heap ownership and `std::shared_ptr` only when ownership is genuinely shared.

A raw pointer or reference should normally express non-owning access, not ownership.

Do not introduce raw `new` or `delete` in application code.

Do not expose handles to private mutable internals.

Make object lifetime and ownership clear from the interface.

---

### 5. Prefer the smallest C++ abstraction that fits

For stateless operations that do not require private class data, prefer non-member, non-friend functions as required by the GNUS C++ standards.

Use a class when state, invariants, ownership, or encapsulation require one.

Use an abstract interface when callers need to depend on a contract rather than an implementation.

Do not create a class merely to hold unrelated helper functions.

Do not create an interface for a single implementation unless it represents a real architectural boundary, test seam, platform boundary, or dependency that callers must not own directly.

---

### 6. Keep public contracts small and stable

Public headers are contracts.

Do not expose internal containers, synchronization primitives, storage layouts, implementation-only types, or third-party details without need.

Minimize header dependencies and forward-declare types where the GNUS standards allow it.

A caller should not need to understand implementation details to use a component correctly.

Changes to public headers deserve more scrutiny than equivalent `.cpp` changes because they increase coupling and build impact.

---

### 7. Errors are part of the contract

Use the project's established `outcome::result<T>` pattern for fallible operations, especially hot paths.

Do not use exceptions as an informal alternate error channel where the surrounding code uses `outcome::result`.

Do not convert errors into success, empty values, logs, or ignored return values unless the contract explicitly requires that behavior.

Use assertions for programmer errors and invariants, not for expected runtime failures.

Destructors must never throw.

---

### 8. Preserve portability

Keep platform-specific behavior behind the project's platform abstraction.

Do not add OS-specific `#ifdef` branches to normal source files.

Use `Platform.hpp`, platform-specific implementations, and CMake source/include selection as required by the GNUS standards.

Do not add compiler-specific behavior unless it is isolated behind the same kind of boundary.

### 9. SOLID discipline — the adapter never owns a rule

Binding on every GSD agent (executor, planner, reviewer). The layer map is fixed: `src/lib` owns domain rules · `src/ffi` translates and delegates · `src/app` displays. Coupling runs upward only — a rule may never move up into the adapter (added after the 2026-11-03 whole-project coupling audit found the FFI layer had become a fifth domain module: join derivation, role gates, topic prefixes, and dormancy all duplicated there).

- **S — Single responsibility.** A new domain rule (who joins what, who may act, what derives from what) lands in its owning `src/lib` module in the same change. An FFI arm that computes, filters, or re-decides a domain outcome has two reasons to change — split it before adding to it.
- **O — Open/closed via the owner.** Behavior changes extend the owning lib module and its tests; callers and adapters switch to the new contract. Never branch domain behavior inside an adapter arm or a Dart widget to avoid touching the owner.
- **L — Adapter delegates, never re-implements.** If `src/ffi` or `src/app` contains the same formula, threshold, prefix, regex, or state check as `src/lib`, that is a defect even when the answers agree today.
- **I — Small contracts.** New lib surface exposes the smallest complete API; adapters receive computed results, not raw catalog state to re-filter.
- **D — Depend on the lib contract.** Adapters call lib functions for every rule outcome. The only strings/knowledge an adapter owns are FFI plumbing (handles, event envelope shape) — never domain facts.

Tripwire (grep before merge): a changed `src/ffi/**` or `src/app/lib/**` file must not add domain literals (`"gcs/"` topic/key prefixes, role names, limits, dormancy thresholds) or rule arithmetic. If the rule is nameable, it belongs in `src/lib`; move it there and call it.

---

## C++ implementation rules

For every new or modified C++ file:

- Target **C++17 only**. Do not introduce C++20 or later features.
- Follow the repository `.clang-format`; do not hand-format against it.
- Follow Required `.clang-tidy` checks.
- Use the GNUS naming conventions for new code.
- Use Allman braces and always brace control statements.
- Initialize variables at declaration.
- Use `nullptr` for null pointers.
- Use explicit C++ casts where conversion is required.
- Preserve `const` correctness.
- Use `enum class` instead of unscoped enums.
- Do not use `goto`.
- Do not compare floating-point values directly for equality.
- Prefer `constexpr` or `inline constexpr` to value macros.
- Use `.hpp` for C++ headers and `.cpp` for C++ sources.
- Keep public functions and interfaces documented in the header.
- Give every source/header the required Doxygen-compatible file header.
- Prefer standard algorithms and range-based loops when they make the code clearer.
- Keep functions focused; roughly 100 lines is the upper guideline, not a target.
- Include only what a header directly needs.
- Use project-root-relative paths for internal includes.
- Use angle brackets for standard and third-party headers.
- Keep class member ordering consistent with the GNUS standard.

Do not invent a competing local C++ style.

---

## Change discipline

Before implementing a non-trivial change:

1. Find the domain owner.
2. Search for existing implementations of the same rule or knowledge.
3. Identify the public contract that should own the behavior.
4. Refactor existing code first if the new behavior would otherwise create duplication or cross-domain coupling.
5. Keep that refactor behavior-preserving.
6. Implement the behavioral change.
7. Add or update tests at the owning module's boundary.

Do not use function-level includes, globals, singletons, callbacks, friend access, inheritance, templates, macros, or new abstraction layers merely to route around a bad dependency. Fix the dependency when practical.

---

## Verification is a gate, not a promise

A rule that matters should be enforced by tests, the compiler, `clang-tidy`, `clang-format`, CMake, CI, or another automated check whenever practical.

Before declaring C++ work complete:

1. format changed C++ files with the repository `clang-format`;
2. run `clang-tidy` on changed files and clear Required findings;
3. build the affected targets without errors or warnings;
4. run the relevant tests;
5. confirm that a refactor-only change did not alter behavior.

Never claim a check passed unless it was actually run.

If a required check cannot be run, state exactly which check was not run and why.

## CI Policy: No Blind Reruns (MANDATORY)

**CI runners are limited, costly resources. Never waste runner time on builds that have no verified reason to succeed.**

This policy applies to all GitHub Actions workflows, including self-hosted Windows (`sh-win11`), Azure ARM, and other runners.

### 1. Never rerun CI to diagnose a failure

- **NEVER** use `gh run rerun --failed`, `gh run rerun --all`, or GitHub's "Re-run all jobs" as a diagnostic tool.
- **NEVER** rerun a failed build just to see whether it passes this time.
- **NEVER** assume a merged fix will appear in a rerun of an existing workflow.
- **NEVER** trigger expensive builds before checking the failure and the source being built.
- Do not run multiple CI attempts while guessing at fixes.

### 2. Diagnose failures before taking action

When a CI job fails:

1. Retrieve the failed job's logs using `gh run view <run-id> --log-failed`.
2. Identify the exact compiler error, test failure, missing dependency, or infrastructure problem.
3. Locate the relevant code and determine the cause.
4. Identify the specific fix and its commit SHA.
5. Verify that the fix addresses the observed failure.
6. Confirm that the fix exists in the **exact commit or merge ref** that the next build will check out.

Use local builds, targeted tests, static analysis, or code inspection whenever practical. Prefer these over consuming remote runner time.

### 3. Verify the actual build ref

**GitHub Actions reruns use the original run's commit and ref.**

For `pull_request` workflows:

- GitHub commonly builds a synthetic merge commit combining the PR branch and its base branch.
- A rerun uses the original workflow's SHA and ref, not a newly updated merge.
- Merging a fix into the base branch does not make that fix available to an earlier run's rerun.
- When the original merge ref lacks a fix, update the PR branch and push it to trigger a fresh workflow run.

Before rerunning, inspect the workflow's checkout behavior and determine the actual commit it will build. Do not rely solely on the current state of the base branch or the PR.

Where commit ancestry applies, verify inclusion with:

`git merge-base --is-ancestor <fix-sha> <build-sha>`

An exit code of `0` confirms that the fix commit is an ancestor of the build commit. If the fix was cherry-picked or applied differently, inspect the actual source contents instead.

**If the fix cannot be confirmed in the build ref, STOP. Do not rerun.**

### 4. Use the smallest possible CI workload

Once the fix and build ref have been verified:

- Prefer local validation before invoking CI.
- Run only the affected tests or jobs when possible.
- For source-code fixes, trigger a fresh run containing the fix rather than rerunning an obsolete workflow.
- For confirmed transient infrastructure failures, retry only the affected job, and only when evidence supports a retry.
- Avoid restarting successful jobs or unrelated matrix entries.
- Do not launch overlapping builds for the same change without a clear reason.

A transient failure is not permission to retry blindly. If its cause remains unknown, ask before spending more runner time.

### 5. Report evidence before triggering a build

Before starting another CI attempt, establish:

- **Failure:** The specific error from the failed job.
- **Cause:** Why the previous attempt failed.
- **Fix:** What changed and which commit contains it.
- **Build ref:** The commit or merge SHA the next workflow will use.
- **Verification:** Evidence that the fix is present in that ref.
- **Scope:** The minimum jobs required to validate the change.

If any critical detail is missing, investigate further rather than starting a build.

### 6. Resource conservation is a priority

Self-hosted CI runners consume real hardware, compute time, electricity, and developer capacity. A failed build may waste 4–13 minutes or more per job.

Treat runner time as a limited resource:

- Minimize redundant compilation.
- Avoid duplicate or speculative workflows.
- Reuse valid test results where appropriate.
- Prefer targeted tests over full matrix builds during development.
- Cancel obsolete runs when safe and appropriate.
- Never use remote CI as a substitute for basic local troubleshooting.

### Absolute rule

**NO VERIFIED FIX IN THE BUILD REF = NO CI RERUN.**

For a proven infrastructure failure, a single targeted retry may be justified. Otherwise, diagnose locally, correct the source, verify the exact build ref, and only then trigger the smallest necessary CI workload.

When uncertain, stop and report the findings instead of consuming runner resources.