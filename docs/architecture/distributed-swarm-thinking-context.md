# 16 Distributed Swarm Thinking Context Architecture
## 16.1 Purpose

This document extends the GeniusCognitiveSystem v1 architecture with a swarm-native thinking context model that explains how routing, memory, experts, synthesis, verification, and user-visible reasoning traces work together.

The goal is to make GeniusCognitiveSystem more than a routed collection of specialists. Instead, the system should support structured collaborative reasoning across local and distributed workers, while keeping the reasoning process inspectable, modular, grounded, and efficient.

## 16.2 Why this section exists

The current architecture describes:

- a Semantic Core
- role-based Expert Models (including ELM and EJM contracts)
- domain-specific experts
- a router plus planner
- swarm execution with reputation-weighted consensus
- grounding, verification, and secure agent execution

That is a strong foundation, but it does not fully describe the emerging architecture implied by the distributed swarm discussions:

- router plus memory governor behavior
- bridge block and fact-based context construction
- primary and secondary expert orchestration
- synthesis of multiple expert outputs into one coherent answer
- user-visible swarm thinking traces

This document formalizes those concepts so future routing, specialist, grounding, and quantization decisions have a shared reference.

## 16.3 Architectural intent

GeniusCognitiveSystem should evolve from a simple routed model into a distributed swarm reasoning system with five cooperating layers:

1. **Context and memory layer**
2. **Routing and planning layer**
3. **Primary and secondary expert execution layer**
4. **Verification, grounding, and synthesis layer**
5. **User-visible thinking context layer**

This allows the system to divide cognitive labor across smaller, specialized reasoning units instead of forcing one dense model to perform planning, solving, verification, formatting, grounding, and reconciliation all at once.

## 16.4 Core design principles

### 16.4.1 Structured collaborative reasoning over monolithic reasoning

Instead of distilling one global reasoning style into one model, GeniusCognitiveSystem should let multiple experts contribute distinct reasoning functions such as planning, solving, checking, grounding, and refinement.

### 16.4.2 Memory-guided context instead of brute-force long context

The system should retrieve and assemble compact, high-value context using Bridge Blocks, facts, policies, and user preferences rather than pushing large raw histories into the prompt.

### 16.4.3 Inspectable swarm thinking

The system should preserve a structured record of which experts were called, what context they used, what they produced, and how the final answer was formed.

### 16.4.4 Reputation-aware specialization

Consensus and routing should consider role-specific and domain-specific reputation rather than relying only on generic node quality.

### 16.4.5 Quantization-aware modularity

Specialist boundaries should be chosen so that SGFP4 (FP4 Ultra v1 and quadtree v2 profiles), Turbo Quant, and Sparse-V can be applied efficiently to the Semantic Core, experts, and execution stages without unnecessary coupling.

## 16.5 System overview

### 16.5.1 High-level flow

1. User sends a request.
2. Router and memory governor determine task type, complexity, grounding needs, and required context.
3. Relevant Bridge Blocks, facts, policies, private knowledge sources, and user preferences are assembled.
4. A primary expert is selected for fast draft generation.
5. Optional secondary experts are selected for critique, verification, grounding, formatting, or domain augmentation.
6. A synthesis stage merges outputs into a single user-facing response.
7. A structured thinking trace is recorded and optionally exposed in the interface.
8. New facts, events, and Bridge Blocks are written back to memory.

## 16.6 Thinking context model

### 16.6.1 Definition

A thinking context is the structured, inspectable representation of how the swarm arrived at an answer.

It is not raw hidden chain-of-thought. Instead, it is a high-level event and artifact record that may include:

- routing decisions
- memory blocks selected
- facts and policies used
- private knowledge sources consulted
- grounding sources consulted
- primary draft identity and latency
- secondary expert critiques
- bounded judgment artifacts, including choice distributions, calibration/uncertainty, and expert identity
- judgment dependency mode and state/branch references when applicable
- synthesis decisions
- final answer lineage

### 16.6.2 Why this matters

This lets GeniusCognitiveSystem provide the benefits of inspectable reasoning without depending on exposing unrestricted internal token-level chain-of-thought.

It also creates a reusable debugging and training artifact for improving routing, verification, grounding, consensus, and bounded EJM decision quality.

## 16.7 Memory and context construction

### 16.7.1 Bridge Blocks

Bridge Blocks are structured memory chunks that summarize short windows of prior interaction, task state, or workflow history. They should be small enough to retrieve efficiently and rich enough to preserve multi-step context.

Suggested contents:

- topic or task label
- turn span
- summary
- entities and files involved
- timestamps
- confidence and freshness metadata

### 16.7.2 Fact store

The fact store contains typed memory entries such as:

- user preferences
- project conventions
- tool configuration
- active branch, environment, or file references
- confirmed constraints and invariants

### 16.7.3 Profile layer

A profile layer stores stable user or project preferences such as tone, preferred language, formatting preferences, and workflow constraints.

### 16.7.4 Retrieval flow

1. Lightweight prefilter based on tags, recency, task type, and entities.
2. Memory governor selects the most relevant Bridge Blocks, facts, and policies.
3. Temporal, provenance, and policy conflicts are resolved.
4. A compact context packet is generated for experts.

## 16.8 Specialist taxonomy

The current architecture distinguishes between the Semantic Core, role specialists, and domain specialists.

### 16.8.1 Role specialists

#### 16.8.1.1 Planner and Memory Governor Specialist

Responsibilities:

- classify requests
- estimate complexity
- decide whether retrieval is needed
- select Bridge Blocks, facts, and policies
- decide whether to use core only, an expert path, or swarm mode

#### 16.8.1.2 Primary Draft Specialist

Responsibilities:

- generate the first coherent draft quickly
- optimize for latency and acceptable quality
- stream output to the user and to subscribing specialists

This may be the Semantic Core in some requests, but should be treated as a role with explicit performance targets.

#### 16.8.1.3 Verifier Specialist

Responsibilities:

- check candidate answers for logical or arithmetic consistency
- compare draft outputs against retrieved facts, grounded sources, and tool results
- flag contradictions, omissions, and invalid assumptions

#### 16.8.1.4 Synthesizer or Arbiter Specialist

Responsibilities:

- compare multiple candidate outputs and critiques
- merge, select, or revise them into one coherent answer
- preserve the strongest parts of each contributor
- generate a trace of what changed and why

#### 16.8.1.5 Refiner and Formatter Specialist

Responsibilities:

- improve clarity, concision, and structure
- enforce output schemas or response templates
- apply user or project style preferences
- separate language cleanup from logical verification

#### 16.8.1.6 Grounding Specialist

Responsibilities:

- retrieve or align evidence from approved public or private sources
- support factual validation
- help correction or regeneration when conflicts are found

### 16.8.2 Domain specialists

#### 16.8.2.1 Numeric Specialist

Focused on arithmetic, ratios, finance-style calculations, word problems, and numeric decomposition.

#### 16.8.2.2 Symbolic Math Specialist

Focused on algebraic manipulation, equations, symbolic forms, and mathematically structured derivations.

#### 16.8.2.3 Tool and Execution Specialist

Focused on:

- formatting tool calls
- waiting for tool responses
- parsing results
- integrating tool outputs safely into ongoing reasoning

#### 16.8.2.4 Code Specialist

Focused on source-level reasoning, patch generation, implementation details, and development workflows.

#### 16.8.2.5 Domain Grounding or Workflow Specialist

Focused on retrieval-backed answer shaping, evidence-aware response drafting, and tenant-specific workflow support.

## 16.9 Recommended evolution from current specialists

### 16.9.1 Current state

- Semantic Core
- initial role experts
- initial domain experts

### 16.9.2 Recommended near-term state

- Semantic Core
- Planner and Memory Governor
- Numeric Specialist
- Math Verifier
- Refiner and Formatter Specialist
- Grounding Specialist

### 16.9.3 Recommended medium-term state

- Semantic Core
- Planner and Memory Governor
- Primary Draft role
- Numeric Specialist
- Symbolic Math Specialist
- Verifier Specialist
- Synthesizer or Arbiter Specialist
- Refiner and Formatter Specialist
- Tool and Execution Specialist
- Grounding Specialist
- Code Specialist

## 16.10 Routing model

### 16.10.1 MVP routing

The current rule-based router can be extended without major architectural changes.

Suggested routing heuristics:

- low complexity and no special constraints: Semantic Core only
- high numeric density: Numeric Specialist
- numeric answer with moderate or high risk: Numeric Specialist followed by Math Verifier
- rewrite, cleanup, or style-sensitive output: Refiner and Formatter Specialist
- structured output request: Refiner and Formatter Specialist with formatting mode
- tool-using task: Tool and Execution Specialist plus Tool Intermediary path
- grounding-sensitive request: Grounding Specialist or grounding service
- ambiguous or multi-part task: Planner and Memory Governor first
- high complexity or uncertainty: swarm mode with synthesis

### 16.10.2 Future learned routing

A learned router can later use features such as:

- prompt embeddings
- complexity estimate
- prior specialist success by domain
- latency budget
- confidence of primary draft
- disagreement between nodes or specialists
- required grounding level
- private corpus match quality
- execution traces

## 16.11 Execution patterns

### 16.11.1 Core-only response

For simple requests, the Semantic Core can answer directly.

### 16.11.2 Sequential specialist chain

The system can run:

- Planner -> Primary Draft -> Verifier -> Refiner

This is useful on a single node or where network overhead must be minimized.

### 16.11.3 Distributed swarm execution

A fast primary expert generates a draft while secondary experts review, ground, or augment it in parallel. A synthesis stage combines outputs into one final answer.

### 16.11.4 Streaming draft with delayed refinement

The system may stream the primary draft to the user immediately while:

- secondary experts subscribe to the draft
- verifier and formatter specialists prepare improvements
- synthesizer produces a final revision or patch

This provides low latency while preserving swarm quality improvements.

## 16.12 Thinking trace schema

A thinking trace should be a structured artifact, not an opaque text blob.

Suggested fields:

- request ID
- user query
- routing decision
- selected Bridge Blocks
- selected facts and policies
- grounding sources
- chosen primary expert
- draft latency
- secondary expert outputs
- synthesis actions
- final answer ID
- reputation updates triggered

### 16.12.1 Example trace sections

- Routing
- Memory used
- Grounding used
- Draft generation
- Verification and critique
- Synthesis changes
- Final response lineage

## 16.13 Relation to consensus and reputation

The reputation and consensus layer should evolve from broad domain scores toward role-aware and specialist-aware scores.

### 16.13.1 Current score types

The current design tracks global and skill-oriented scores such as math, grounding, formatting, and verification.

### 16.13.2 Recommended future score types

- Planner score
- Numeric solve score
- Math verify score
- Tool execution support score
- Formatting score
- Grounding score
- Synthesis score

This allows the swarm to weight outputs not only by node quality but also by demonstrated competence in specific reasoning roles.

## 16.14 Interaction with SGFP4, Turbo Quant, and Sparse-V

### 16.14.1 Semantic Core

The Semantic Core is the best target for aggressive compression, because it is always active and dominates memory footprint.

### 16.14.2 Small specialists

Role and domain specialists can often be smaller and more targeted. This makes them strong candidates for task-specific quantization strategies, including more aggressive compression where accuracy permits.

### 16.14.3 Verifier and router models

Verifier, planner, and formatting specialists may benefit from different compression tradeoffs than the primary draft model. They often prioritize consistency and control over raw generative breadth.

### 16.14.4 Sparse-V implications

Sparse-V style execution is especially attractive for verifier, planner, and gating models if activation patterns are predictable and routing decisions can be made cheaply.

### 16.14.5 Open quantization questions

The existing documentation does not yet define:

- which specialists should share a backbone versus remain separate models
- whether adapter composition should be preferred over multiple standalone specialists
- whether role specialists and domain specialists should use the same quantization policy
- how reputation should interact with quantization-induced quality drift

These should be documented in future revisions.

## 16.15 Adapter and distillation implications

The current architecture discussions suggest multiple possible implementation paths:

1. separate small specialist models
2. shared semantic backbone with multiple specialist adapters

Both are compatible with the swarm-thinking design, but the documentation does not yet lock in one choice.

### 16.15.1 Specialist implementation and training identity

The architecture now distinguishes cognitive role, public capability contract, processor architecture, and execution backend. A specialist may therefore expose an ELM generation artifact, an EJM judgment artifact/head/readout, or both against one model lineage.

Training and deployment identity should specify:

- which specialists are full models versus adapters/heads/readouts
- how adapters and judgment heads are composed or switched
- whether synthesis, verifier, planner, and router roles share or separate backbones
- which canonical decision corpora and target-specific Distillation Views feed each EJM capability
- which tokenizer/template/readout contract compiles a semantic decision record for the target
- which evaluation sets and calibration/permutation/OOD gates measure each specialist role and capability

### 16.15.2 Distillation targets by role

Potential distillation targets include:

- planner traces
- verifier judgments and calibrated choice distributions
- routing and specialist-selection judgments
- synthesis revisions and arbitration choices
- tool call correction traces
- formatting and schema repair examples
- contradiction, grounding, risk, and evidence judgments

Language-generation training and bounded-judgment training should remain distinct even when they share one specialist lineage. ELM distillation may train generated text; EJM distillation should preferably train semantic decision distributions/outcomes through a target-specific view rather than copying target-token IDs into the canonical corpus.

For JEV-style EJM training, shared state is stored once and multiple decision branches reference it. Independent branches may share prefix/KV or equivalent processor state but cannot observe sibling questions or answers. This is different from monolithic reasoning distillation and should be described as capability- and role-specific distillation rather than only domain-specific fine-tuning.

### 16.15.3 Swarm trace to EJM training-shard conversion

A qualified swarm trace may produce EJM training material through the Cognitive Evolution / EGGROLL pipeline:

```text
Thinking Trace
    ↓
Canonical Decision State + Decision Branches
    ↓
Target-Specific Distillation View
    ↓
State Shard + Branch Shard
    ↓
Beehive-local EGGROLL evaluation
    ↓
Promoted adapter/head/readout artifact
```

The trace should preserve model/expert lineage, capability, source context/provenance, judgment family, dependency semantics, probabilities/outcomes, policy/privacy scope, and artifact versions required for deterministic replay. Multiple target experts may reference the same canonical record while retaining independent calibration and promotion histories.

### 16.15.4 Teacher selection matrix

Use this December 2026 shortlist to choose offline trials by capability. The first teacher is a starting choice. Rank teachers by what the deployed student learns on held-out tasks. No row claims a measured GCS win. A new teacher release triggers evaluation only.

| Skill | First teacher | Compare with | Training task | Acceptance test |
| --- | --- | --- | --- | --- |
| Intent and meaning | Qwen4 | Olmo | Map paraphrases to a typed request. Preserve negation, dates and units. | Compare every slot with reviewed labels. Ask on ambiguous intent. |
| Planner and memory governor | Qwen4 | V4.1 Flash | Choose core, expert or swarm and the smallest permitted evidence set. | Measure route accuracy and excess retrieval. Reject private context leaks. |
| Primary draft | Qwen4 | Olmo | Write short answers from a fixed evidence packet. | Blind review for facts and omissions. Measure time to first token. |
| Verifier | V4 Pro | V4.1 Flash | Label contradictions and missing evidence in deliberately flawed drafts. | Measure missed errors and false alarms separately against seeded defects. |
| Synthesizer and arbiter | V4 Pro | Qwen4 | Merge conflicting drafts and record the source for each change. | Check that correct minority claims survive and unsupported claims disappear. |
| Refiner and formatter | Ultra | Qwen4 | Rewrite into a strict schema while preserving amounts and names. | Parse JSON, validate schema and compare original facts field by field. |
| Grounding and retrieval | Reranker | Qwen4 | Rank approved passages including stale and near-match distractors. | Compare recall at five with human choices. Exclude cross-tenant results. |
| Numeric reasoning | V4 Pro | Qwen4 | Turn tax, discount and split-check questions into exact operations. | Verify integer cents, units and rounding with reference code. |
| Symbolic math | V4 Pro | V4.1 Flash | Generate equations, transformations and domain constraints. | Check equivalence and excluded values with a symbolic solver. |
| Tools and execution | V4.1 Flash | Qwen4 | Select a tool, fill arguments and decide when to retry. | Replay against mocks. Reject unintended writes and duplicate effects. |
| Code and repository repair | Qwen4 | Cascade 3 | Fix C++ defects from failing tests and local source snippets. | Build and run hidden regression tests on unseen repositories. |
| Workflow and policy | Ultra | Qwen4 | Select the next permitted step from a versioned business rule. | Compare with approved transitions. Escalate missing rules. |
| Terminal and build diagnosis | Cascade 3 | V4.1 Flash | Turn CMake and compiler errors into one next action. | Replay from a clean build in a sandbox and verify the repair. |
| New repository scaffolding | Cascade 3 | Qwen4 | Turn an interface spec into a small buildable project. | Build cleanly and pass hidden interface and behavior tests. |
| GQHSM-CPP transitions | Qwen4 | Cascade 3 | Map events and guard conditions to a transition table. | Replay legal and illegal paths against a reference state machine. |
| SQL and approved metrics | Qwen4 | XiYanSQL | Choose the approved business metric before generating a query. | Compare rows across multiple read-only fixtures. Reject wrong joins and tenant leaks. |
| Ledger and reconciliation | V4 Pro | Qwen4 | Suggest journal entries for refunds, reversals and partial payments. | Check reviewed account mappings, balance, period locks and exact reconciliation. |
| Restaurant POS | Ultra | Qwen4 | Handle modifiers, split checks, voids and approval requests. | Replay POS fixtures. Verify totals, permissions and a single payment effect. |
| Invoice and receipt capture | PaddleOCR | Qwen3 VL | Extract line items, currency, tax and totals with source regions. | Compare fields to manually entered values and recompute totals. |
| Voice orders | Parakeet | Whisper | Transcribe consented noisy speech with quantities and modifiers. | Measure item, quantity and negation errors against human transcripts. |
| UI and accessibility | Qwen3 VL | Qwen4 | Identify controls from screenshots. Give Qwen4 the equivalent UI tree. | Compare selected control IDs and actions to recorded UI tests. |
| Scientific reasoning | V4 Pro | V4.1 Flash | Derive predictions from supplied facts and identify missing inputs. | Use held-out problems, dimensional checks and expert-reviewed answers. |
| Computational science | V4.1 Flash | V4 Pro | Generate a reproducible calculation from a short experiment brief. | Run in isolation and compare results to independent numerical references. |
| Long-context selection | Qwen4 | V4 Pro | Select facts from long records and compress them into a short packet. | Test conflicting dates, source recall and student context cost. |

#### Candidate checkpoints and license labels

| Name | Publisher model card | License |
| --- | --- | --- |
| Qwen4 | [Qwen4 35B-A3B](https://huggingface.co/Qwen/Qwen4-35B-A3B) | Apache 2.0 |
| Cascade 3 | [Cascade 3 30B-A3B](https://huggingface.co/nvidia/Nemotron-Labs-Cascade-3-30B-A3B) | OpenMDW 1.1 |
| V4.1 Flash | [DeepSeek V4.1 Flash 1214](https://huggingface.co/deepseek-ai/DeepSeek-V4.1-Flash-1214) | MIT |
| V4 Pro | [DeepSeek V4 Pro](https://huggingface.co/deepseek-ai/DeepSeek-V4-Pro) | MIT |
| Ultra | [Nemotron 3 Ultra NVFP4](https://huggingface.co/nvidia/NVIDIA-Nemotron-3-Ultra-550B-A55B-NVFP4) | OpenMDW 1.1 |
| Olmo | [Olmo 3.1 32B Instruct](https://huggingface.co/allenai/Olmo-3.1-32B-Instruct) | Apache 2.0 |
| XiYanSQL | [XiYanSQL 7B 2502](https://huggingface.co/XGenerationLab/XiYanSQL-QwenCoder-7B-2502) | Apache 2.0 |
| Reranker | [Qwen3 Reranker 8B](https://huggingface.co/Qwen/Qwen3-Reranker-8B) | Apache 2.0 |
| PaddleOCR | [PaddleOCR VL 1.5](https://huggingface.co/PaddlePaddle/PaddleOCR-VL-1.5) | Apache 2.0 |
| Qwen3 VL | [Qwen3 VL 32B Instruct](https://huggingface.co/Qwen/Qwen3-VL-32B-Instruct) | Apache 2.0 |
| Parakeet | [Parakeet TDT 0.6B v3](https://huggingface.co/nvidia/parakeet-tdt-0.6b-v3) | CC BY 4.0 |
| Whisper | [Whisper large v3](https://huggingface.co/openai/whisper-large-v3) | Apache 2.0 |

Keep [Kimi K3.1 Pro](https://huggingface.co/moonshotai/Kimi-K3.1-Pro) as a benchmark reference pending review of its [custom terms](https://huggingface.co/moonshotai/Kimi-K3.1-Pro/blob/main/LICENSE). Open weights alone do not establish rights to training data. Before generating examples, record the exact checkpoint revision, applicable license and hosted terms, approved input scope and permitted output use. Never send private examples to an unapproved teacher.

#### Comparing teachers

1. Split cases by project, tenant or task family before generation. Keep evaluation cases and answers out of training, replay and teacher prompts. Give each candidate the same permitted scenarios, evidence and tool budget.
2. Match labels to the target. A reranker supplies relevance judgments. Speech and vision teachers can supply transcripts or fields for a text ELM. Compare the same downstream outcomes across input formats. Keep EJM decisions in the semantic form defined in §16.15.2.
3. Check examples with executable tests, reviewed policies or independent labels. Resolve disagreements with evidence. Reject unresolved examples. Record the teacher, prompt, tools, source scope, verification result and cost per accepted example.
4. Train separate copies of the same incumbent with equal training budgets and matched SGFP4 settings. Compare each with the unchanged incumbent before and after EGGROLL refinement. Track task success, critical errors, calibration where applicable, latency and peak memory per skill. Repeat close results across seeds. Keep the incumbent if the gain is uncertain.

Apply the [incremental redistillation and retention rules](eggroll-swarm-retraining.md#19145-incremental-redistillation-and-learning-retention) before promotion.

## 16.16 Summary

The distributed swarm thinking context architecture turns GeniusCognitiveSystem from a simple modular model into a collaborative reasoning system.

It does this by making the following explicit:

- memory-guided context assembly
- role-based specialist decomposition
- primary and secondary expert orchestration
- grounding-aware verification
- synthesis and arbitration
- visible reasoning traces
- future specialist-aware consensus

This architecture is the bridge between the current GeniusCognitiveSystem v1 execution model and a more advanced distributed SLM swarm capable of transparent, modular, grounded, and reputation-aware reasoning.
