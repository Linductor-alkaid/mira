<div align="center">
  <img src="docs/mira.png" alt="Mira" width="160" />

  # Mira

  **A cross-platform native AI Agent Runtime in modern C++**

  [![CI](https://github.com/Linductor-alkaid/mira/actions/workflows/ci.yml/badge.svg)](https://github.com/Linductor-alkaid/mira/actions/workflows/ci.yml)
  [![License: AGPL v3](https://img.shields.io/badge/License-AGPL_v3-blue.svg)](LICENSE)
  ![C++20](https://img.shields.io/badge/C%2B%2B-20-00599C.svg)
  ![Platforms](https://img.shields.io/badge/platform-Linux%20%7C%20Windows%20%7C%20Android-lightgrey)

  [English](README.md) · [简体中文](README_zh.md)
</div>

---

> **M46-04: restricted intake and reply delivery, not a released SDK.** The [new service](docs/api/managed-conversation.md) has one conversation entry: `open + receive`.
> Inputs persist across restarts. With `Infer`, Mira can process an input without sending anything. An additional `CompareInputs` grant allows Mira to compare recent inputs on the same route and decide whether to accept a correction or withdrawal, without calling tools. On authorized routes, Mira can use `exec` directly or use `read`, `grep`, `edit` and `write` with trusted platform adapters. The host defines its own communication tools. `Send` alone creates none. An explicit tool call can target someone other than the sender. After a restart, `ReconcileDelivery` permits checking the original operation, never resending it. Once delivery is confirmed, Mira records the reply before releasing its intake slot. A restart finishes a missing record without contacting the channel again. `progress` shows delivery and recording status, not reply text. Use a fresh private test directory; there is no legacy fallback or migration.

Mira is a runtime for building autonomous agents that perceive an environment,
reason with an LLM/VLM, act, and verify the outcome through an environment
adapter. The runtime loop is explicit:

```
Observe -> Reason -> Plan -> Act -> Verify
```

- **Platform-independent core.** Host capabilities (Android, Windows, Linux,
  simulators, robots) enter only through Platform Adapters; the core never
  touches a platform SDK.
- **kairo-owned concurrency.** Every async task, timer, blocking-I/O worker,
  and shutdown path is managed by the bundled
  [kairo](third_party/kairo) (the library was named Executor before v0.6.0). Mira's own code creates no threads of its own.
- **API-first model layer.** OpenAI-compatible providers behind `IModelProvider`;
  model output is parsed and validated into structured decisions before anything
  reaches the environment.
- **One tool catalog.** [Native tools](docs/api/model-agent-loop.md#原生工具目录),
  [MCP over HTTP](docs/api/model-agent-loop.md#由-mira-建立-mcp-http-会话), and
  [Linux stdio servers](docs/api/model-agent-loop.md#由-mira-建立-mcp-stdio-会话)
  share discovery and per-task authorization. Approve local executables separately.

## Architecture

Hosts provide environment, model, tool and channel adapters. Mira owns orchestration and state.
The diagram shows internal modules, not a recipe for assembling a loop. See the [host surface](docs/api/host-api-surface.md).

```mermaid
flowchart TB
    app["Host application"]

    subgraph core["Mira core — platform-independent"]
        direction LR
        loop["Agent runtime<br/>state machine · events · recovery"]
        model["Model gateway<br/>OpenAI-compatible"]
        wf["Workflow runtime"]
        ctx["Context intelligence<br/>& memory"]
        ws["World state"]
    end

    subgraph adapters["Platform adapters"]
        sim["Simulator"]
    end

    subgraph transports["Transports"]
        net["net_transport"]
        tls["openssl / mbedtls"]
    end

    store["state_store<br/>SQLite/WAL checkpoint & memory"]
    exec["kairo<br/>async · timers · I/O · lifecycle"]

    app --> service["Mira::memory_host"]
    service --> core
    core -->|"contracts"| adapters
    model --> transports
    core --> store
    core -.->|"owns all concurrency"| exec
```

Host target and adapters (`find_package(Mira 1.0.0 EXACT CONFIG REQUIRED)`):

| Target | Purpose |
| --- | --- |
| `Mira::memory_host` | Single service contract for intake, inspection, controls, workflow definitions and close |
| `Mira::simulator_adapter` | Reference `IEnvironment` implementation (simulated device) |
| `Mira::net_transport` | Portable socket HTTP/SSE transport (POSIX + Winsock, proxy-aware) |
| `Mira::openssl_transport` | Optional OpenSSL TLS channel (Unix, where OpenSSL is found) |
| `Mira::mbedtls_transport` | Cross-platform TLS channel on pinned Mbed TLS |

`Mira::core`, `Mira::state_store` and `Mira::workflow` are link dependencies, not standalone SDKs.
The visual bridge is build-tree only. Perception history is internal.

## Internal capabilities (not acceptance of the new service)

- **Explicit agent state machine** — each loop phase is a bounded, observable,
  interruptible work unit. Every task records ordered, versionable events;
  terminal states are idempotent, so late model responses cannot resurrect a
  cancelled task.
- **Structured model decisions** — raw model text never drives platform input.
  Decisions and actions are validated, typed, and mapped to discrete or
  continuous actions with one uniform, cancellable result semantics.
- **Workflow runtime** — declarative contracts plus an executor for them:
  interruption patches, trajectory compilation from demos, app-model navigation,
  learning from failures, and `WaitingAgent` recovery orchestration.
- **Context intelligence** — retrieval, reranking, and semantic consolidation
  layers; working-context snapshots with watermark/event-count auto-curation;
  memory promotion under a verified-only discipline; subagent fork/merge with
  schema-tracked provenance.
- **World state** — a bounded projection of the observed environment
  (`Believed` / `Stale` / `Unknown` assumptions) that can be rebuilt by replay.
- **Safety & reproducibility** — permission gates, secret redaction in logs,
  observer callbacks isolated from the critical path, and replay that
  distinguishes recorded results from real side effects.

## Project status

See the [implementation plan](docs/plans/mira-implementation-plan.md) for current progress. The following notes predate the cutover.

All implementation milestones **M0–M27** of the
[implementation plan](docs/plans/mira-implementation-plan.md) are delivered, and
CI is green across the full matrix (Linux GCC/Clang, Windows MSVC, Android NDK
arm64/x86_64 cross-builds, ASAN/UBSAN/TSAN, clang-tidy/format and architecture
gates). The first stage of the principal-level interaction layer, **M28**, is
delivered: locally green (119/119, 118/118 under TSAN) and CI green across the
full matrix (24/24).

The memory vector leg gained a real producer in the 2026-11 maintenance round
([DEC-111](docs/decisions/DEC-111-memory-embedding-producer-and-vector-identity.md)):
a Core OpenAI-compatible `/v1/embeddings` protocol adapter over the injected
`IHttpTransport`, deterministic `EmbedderId` comparability guarding (store
schema 1.2), and opt-in recall-side query vectors that degrade instead of
failing. Real-provider smoke evidence is still pending and recorded as such.

The write side also gained the DEC-115 layered write policy: conflicting
claims coexist as bounded preserved alternatives (era succession, not
observation time, decides when an authoritative claim is replaced), duplicate
deliveries accumulate evidence on the incumbent instead of being dropped,
verification is promoted strictly upward with evidence (HumanConfirmed stays
terminal), and truncation is reported instead of silent. Security gates
(secrets, injection, invalid records) are unchanged, and the DEC-109
propose/approve API keeps its mandatory approval.

The write side gained a model-assisted extraction supply in the 2026-11
maintenance round ([DEC-114](docs/decisions/DEC-114-extraction-model-supply.md)):
`ProviderConsolidationModel` turns recorded events into memory candidates over
an injected `IModelProvider` (numbered event transcript, strict-JSON output
contract, fail-closed parsing), and `wire_extraction_supply` assembles both
supply surfaces — direct consolidate() and the memory agent's Record/Compress
processor — in one validated call. Model proposals still pass the same policy
pipeline (verification stripping, injection gate, claim-key conflicts, human
approval), and a model outage degrades to the deterministic path by default;
extraction remains opt-in with no default behavior change.

Memory retrieval gained hybrid fusion in the 2026-11 maintenance round
([DEC-112](docs/decisions/DEC-112-hybrid-retrieval-fusion.md)): an opt-in RRF
fusion mode over the FTS5 + bounded-cosine legs, structured metadata columns
(labels/importance, store schema 1.3), near-duplicate suppression, and an
OpenAI/Cohere-style `/v1/rerank` adapter behind the host-injected
`IContextReranker` contract (live-provider smoke verified). The default-wiring
round ([DEC-113](docs/decisions/DEC-113-hybrid-retrieval-default-wiring.md))
then made the benchmark-backed E-configuration the shipped default: store
fusion defaults to ReciprocalRank (identical to the lexical ordering when no
query vector is present), and `wire_hybrid_retrieval` installs the embedding
producer, the remote reranker and near-dup suppression in one validated call.

The lexical leg under both of them was rebuilt afterwards
([DEC-147](docs/decisions/DEC-147-lexical-segmentation-and-query-composition.md)).
Its FTS5 tokenizer treated an unspaced Chinese sentence as one term, and its
query required every word to appear, so the shipped store answered 2 of the
benchmark's 20 queries from the lexical leg alone. A dictionary-free
segmentation contract (`mira/text_segmentation.hpp`) now feeds the in-process
leg and both durable FTS5 indexes: words and single characters are indexed,
a query matches them with OR and is ranked by bm25, and a multi-word question
returns what shares any of its words while `exact_terms` stays the mandatory
filter. With the diversity cap lifted, pure-lexical Recall@10 on the benchmark
dataset went from 0.100 to 0.95, and a ctest gate keeps it above 0.90. Two
defects the old AND semantics had masked are fixed with it: the lexical leg
ordered multi-hit results weakest-first, and `exact_terms` stopped filtering
when no record matched. The hybrid benchmark figures in the paragraph above
predate this fix and are due for a re-measurement.

Still open — and honestly reported rather than claimed: on-device Android
runtime evidence, real-provider evaluation rounds (DEC-032 Stage E), and the
first stage of the unified behavior trace (DEC-038). Mira ships the runtime and
installable packages; it deliberately contains no product UI or end-user app.

Delivered in **M28**: one principal-level input entry point that decides which
internal session or task a message belongs to, with a durable idempotency
ledger, deterministic routing and a natural-language clarification path
([DEC-068](docs/decisions/DEC-068-interaction-coordinator-and-principal-input-entry.md),
[API manual](docs/api/interaction-coordinator.md)). Still not implemented:
**M29–M31** add execution-time interruption, concurrent attribution and
restart recovery, together with a bounded capacity model, layered forgetting,
and session archival ([DEC-069](docs/decisions/DEC-069-bounded-capacity-and-forgetting-lifecycle.md)).
Since **M28**, the interaction recovery stage **M29** and the managed
subagent / semantic tool selection / memory-agent stages **M34–M36** are
delivered (Linux offline scope), **M30** (long-term memory integration) is in
progress, and **M31–M33** (bounded capacity and layered forgetting, attention
focus, autonomy and interruption budgets) remain planned
([implementation plan](docs/plans/mira-implementation-plan.md)).
Routing quality and capacity figures are **not** yet measured.

The M31 metadata increment now offers optional exclusive SQLite file-length
admission and capacity snapshots
([DEC-116](docs/decisions/DEC-116-bounded-sqlite-memory-files.md)). Workflow
recovery defaults to strict JSON output and supports explicit Text or JsonObject
with the same local validation and bounded generation
([DEC-117](docs/decisions/DEC-117-recovery-output-mode.md)).

## Getting started

Requirements: a C++20 compiler, CMake ≥ 3.20, Ninja. kairo, Mirador, Mbed TLS, and
SQLite are provided as pinned submodules/vendored sources — nothing to install.

```bash
git submodule update --init --recursive
cmake --preset debug          # or release / asan / ubsan / tsan
cmake --build --preset debug
ctest --test-dir build/debug --output-on-failure
```

Windows uses the `windows-debug` / `windows-release` presets; Android
cross-builds use `android-arm64-release` / `android-x86_64-release` (build and
link checks only). The old Android host adapter and C ABI were removed in
[M44-04](docs/plans/m44-public-contract-and-retirement.md). Common CMake options: `MIRA_BUILD_EXAMPLES`, `MIRA_BUILD_TESTS`, `MIRA_WITH_OPENSSL`,
`MIRA_WITH_MBEDTLS`, `MIRA_WITH_PNG`, `MIRA_ENABLE_CLANG_TIDY`.

### Install & consume

Use an empty prefix. See [host dependencies](docs/api/host-api-surface.md) for optional OpenSSL, PNG and Mbed TLS requirements.

```bash
cmake --preset release
cmake --build --preset release
cmake --install build/release --prefix /path/to/install
```

```cmake
find_package(Mira 1.0.0 EXACT CONFIG REQUIRED)
add_executable(my_app main.cpp)
target_link_libraries(my_app PRIVATE Mira::memory_host Mira::simulator_adapter)
```

## Examples

| Example | What it shows |
| --- | --- |
| [`memory_chat.cpp`](examples/memory_chat.cpp) | Durable intake and receipt checks, no model replies (requires Mbed TLS; [guide](docs/api/managed-conversation.md)) |
| [`mcp_digest.cpp`](examples/mcp_digest.cpp) | Compute an unsigned digest from a local tool manifest without connecting to a server or approving tools |

## Platform support

| Platform | Compilers | Level |
| --- | --- | --- |
| Linux x86_64 | GCC 13, Clang 18 | Build + runtime verified (core, transports, state store) |
| Windows x64 | MSVC (VS 2022) | Build + runtime verified (core, transports, state store) |
| Android arm64-v8a / x86_64 | NDK 26.3 (API 24) | Cross-build verified; on-device runtime pending external evidence |

Details and transport/provider interoperability:
[platform matrix](docs/compatibility/platform-matrix.md) ·
[OpenAI-compatible matrix](docs/compatibility/openai-compatible-matrix.md)

## Documentation

Documentation is mostly in Chinese:

- [API manual](docs/api/index.md) — host contract and historical module notes
- [Runtime design](docs/design/mira_runtime_design.md) — architecture, state machine, context/memory, protocols
- [Implementation plan](docs/plans/mira-implementation-plan.md) — milestones, status, verification evidence
- [Decision records](docs/decisions/DEC-001-runtime-executor-ownership.md) — from DEC-001 to DEC-046
- [Evaluation baselines](docs/benchmarks/) — nine recorded benchmark reports
- [Security](docs/security/threat_model_and_confirmation.md) ·
  [Supply chain](docs/supply-chain/direct-dependencies.md) ·
  [Executor feedback ledger](docs/executor_feedback/ledger.md)
- [Contribution conventions](AGENTS.md) ·
  [Project management rules](docs/project/project_management_and_documentation.md)

## Third-party dependencies

| Library | Version | License | Provision |
| --- | --- | --- | --- |
| [Mirador](third_party/mirador) | `2a9f483` | MIT | git submodule |
| [kairo](third_party/kairo) | 0.7.4 | MIT | git submodule |
| [Mbed TLS](third_party/mbedtls) | 3.6.7 (3.6 LTS) | Apache-2.0 (chosen) | git submodule |
| [SQLite](third_party/sqlite) | 3.53.4 | Public domain | vendored amalgamation |

An SBOM is maintained at
[`docs/supply-chain/sbom.cdx.json`](docs/supply-chain/sbom.cdx.json) and enforced
by CI.

## License

Mira is licensed under the [GNU Affero General Public License v3.0](LICENSE).

Third-party dependencies under `third_party/` remain under their own licenses
(listed above) and are not subject to this repository's license.

## Historical integration notes (not applicable to 1.0.0)

Verified-fact host migration: `VerifiedFactPublisher` requires explicit native evidence and a
trusted host lease. Checkpoint documents now use schema 2.0 with fact validity intervals;
rebuild C++ consumers and upgrade readers before enabling the new producer. See the
[protocol migration](docs/compatibility/verified-fact-v1-and-checkpoint-v2.md) and
[verified fact contract tests](tests/contract/verified_fact_test.cpp).

The [offline price host](docs/api/model-price-host.md) demonstrates explicit fixture pricing,
unknown-cost policy and cancellation settlement. Its artificial rates are not supplier quotes.

The [scheduling diagnostics host](docs/api/runtime-scheduling-host.md) reads Runtime routing
counters alongside command rejections and pending results, including overload and shutdown.

Three [offline composition hosts](docs/api/offline-composition-hosts.md) demonstrate Workflow
completion, bounded context requests and conservative recovery, including installed-package builds.

File event logs now persist wall timestamps in [format v2](docs/compatibility/file-event-log-v2.md).
Legacy timestamps are explicitly unavailable; rebuild C++ consumers for the new envelope origin field.
