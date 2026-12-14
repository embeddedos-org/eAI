# eAI BCI intent-decoder contract (BIO2)

**Status:** Contract specification (docs only, 2026-12-13). This document
defines the contract the signal pipeline, intent classifier, and AAC
(augmentative and alternative communication) keyboard must satisfy. It
implements nothing and certifies nothing (see §8).
**Refs:** growth-backlog BIO2 (intent-decoder contract), BIO1 (EoSim BCI
harness — the test surface for this contract), BIO4 (AAC keyboard over a
standard HID input path).
**Companion docs:** `docs/bci/architecture.md` (module shape),
`docs/bci/getting_started.md` (simulator quick start).

## 1. Purpose and scope

The headband's defining function — turning a neural signal into a
communication act — crosses three owners: the signal pipeline
(acquisition + preprocessing), the intent classifier (eAI `bci/`
decoder), and the row–column AAC keyboard on the companion tablet.
Until now no single contract tied them together, so each side could
invent its own answer to the only question that matters for an AAC
user: *when the system is unsure, what does it do?* This contract
answers that question once, for every implementation:

> **When intent is invalid, flag it invalid and stop reporting.
> Never synthesize intent.**

Everything below is that sentence made testable. The safety parents
of this policy are the medical-software disciplines (IEC 62304
software lifecycle, ISO 14971 risk management) that the bioelectronics
track already cites — not the eBCI-Lite datasheet's stack line alone.

## 2. Pipeline shape

```
device ──samples──▶ preprocessor ──window──▶ classifier ──intent──▶ AAC keyboard
(eai_bci_device_ops_t)  (bandpass/notch,     (eai_bci_decoder_ops_t)   (row–column scan,
                         ring buffer)                                  BLE HID, §6)
                                                        │
                                                        └──intent + validity──▶ eIPC
                                                                                 (§7)
```

The in-tree anchors are the existing vtables: `eai_bci_device_ops_t`
(`bci/include/eai_bci/device.h`), `eai_bci_decoder_ops_t`
(`decoder.h`), `eai_bci_output_ops_t` (`output.h`), orchestrated by
`eai_bci_pipeline_t` (`pipeline.h`). This contract constrains what
may flow between them; it does not replace those interfaces.

## 3. Inputs

The classifier consumes a window of preprocessed samples
(`eai_bci_signal_t`: ring of `eai_bci_sample_t`, each with
`channels[EAI_BCI_MAX_CHANNELS]`, `timestamp_us`, and a `quality`
byte). A conforming pipeline guarantees, and a conforming classifier
may assume:

- **Monotonic time.** `timestamp_us` is non-decreasing within a
  stream; a regression or a gap beyond the configured staleness
  bound makes the window invalid (§5), not "approximately current".
- **Declared geometry.** `num_channels` and `sample_rate_hz` are the
  values the device declared at init; a mid-stream change requires
  pipeline re-init, never silent reinterpretation of the window.
- **Quality is data, not decoration.** Electrode fault, saturation,
  or a stale electrode must surface in `quality` (or as a device
  error) before the window reaches the classifier. The EoSim BIO1
  harness injects exactly these faults; a pipeline that hides them
  fails this contract even if its classifier is perfect.
- **Finite samples.** NaN/Inf channel values invalidate the window.
  They are never clamped, zero-filled, or interpolated into a
  plausible-looking signal.

## 4. Outputs: the intent record

The classifier emits at most one intent per decode step, shaped on
the existing `eai_bci_intent_t` (`label`, `confidence`, `class_id`,
`timestamp_us`) **plus the validity semantics this contract adds**:

| Field | Meaning |
|---|---|
| `label` / `class_id` | The decoded class. Meaningful **only** when valid. |
| `confidence` | Classifier score in `[0, 1]`. A score, not a probability claim; consumers must not present it as accuracy. |
| `timestamp_us` | Time of the newest sample in the decoded window — the intent's age is computable by every consumer. |
| validity | `valid` or `invalid`, with a machine-readable reason (§5). **Required by this contract; not yet present in `eai_bci_intent_t`** — adding it (and gating every consumer on it) is the first implementation slice this contract calls for. Until then, no consumer may treat a decoded intent as contract-conforming. |

Rules for valid intents:

- A valid intent is emitted only from a valid window (§3) by a
  classifier whose signature verified (§5.3), at or above the
  configured confidence floor. Below the floor the result is
  `invalid (low-confidence)`, not a best guess.
- Intents are events, not state. Re-emitting the previous intent
  because nothing new decoded is synthesis (§5.2) and is forbidden;
  `eai_bci_pipeline_last_intent()` is a diagnostic accessor, not a
  reporting channel, and consumers must check its timestamp and
  validity before any use.
- The AAC keyboard, not the classifier, owns scan timing: the
  classifier reports *selection intent*; row–column highlighting,
  dwell, and undo are keyboard-side presentation concerns and must
  never feed back into what the classifier reports.

## 5. The invalid-intent safe state

### 5.1 Triggers

Intent is invalid, with the named reason, when any of these holds:

- `stale-data` — newest sample older than the staleness bound, or
  timestamp regression.
- `electrode-fault` — quality flags a fault/saturation on any
  channel the classifier uses.
- `non-finite` — NaN/Inf in the window.
- `low-confidence` — classifier score below the configured floor.
- `decoder-error` — the decoder returns an error status.
- `signature-failure` — classifier signature verification failed
  (§5.3).
- `disconnected` — device not streaming (including BLE link loss on
  the headband→tablet path).

### 5.2 Safe-state behavior

On entering the invalid state the pipeline **must**:

1. Flag the intent invalid with its reason, once, to every consumer
   (AAC keyboard, eIPC, observer callback).
2. **Stop reporting intent.** No further intent events — valid or
   repeated — until a fresh valid window decodes. The keyboard
   freezes its scan highlight and accepts no selection; it does not
   auto-select the highlighted cell, complete a word, or fall back
   to prediction. Prediction/autocomplete, if ever offered, is a
   separate, clearly-labeled keyboard feature and is never emitted
   as, or merged into, decoded intent.
3. Keep reporting *status* (invalid + reason, device state) so the
   user and caregiver can see why communication paused. Silence
   about the failure is as non-conforming as a fabricated intent.

Recovery is symmetric: the first valid window after an invalid
period emits a normal valid intent; there is no latch requiring
manual reset for transient faults, and no "catch-up" burst of
intents for the invalid period.

### 5.3 Classifier-signature failure invalidates intent

A classifier is code that speaks for the user; it is loaded only
under signature. If signature verification of the classifier model
(or its parameters) fails — at load or at any re-verification — then:

- no intent from that classifier is ever valid
  (`invalid (signature-failure)` from the first decode step);
- the pipeline must not fall back to an unsigned, older, or
  "built-in" classifier to keep reporting — a silent downgrade is
  synthesis with extra steps;
- the failure is surfaced as status (§5.2.3), not swallowed.

This mirrors the platform rule that a bitstream/model is code:
signed, verified before use, and a verification failure is a stop,
not a warning.

## 6. AAC keyboard path (BLE HID, BIO4)

The keyboard consumes valid intents over the standard input path
specified by BIO4 — a BLE HID input (Apple's BCI HID category /
Switch Control shape), not a bespoke BLE characteristic protocol
the platform would own forever. Contract points at this boundary:

- Only valid intents become HID reports. An invalid flag produces
  **no report** (and, where the HID profile supports it, an explicit
  "no selection" state) — never a repeat of the last report.
- HID report timing must preserve intent timestamps' ordering;
  out-of-order delivery after a reconnect is dropped, not replayed.
- Pairing/bonding failure is `disconnected` (§5.1): the headband
  reports status, the keyboard shows the paused state, and neither
  side buffers selections for later delivery.

BIO4 owns the HID descriptor and tablet-side decoding details; this
contract owns only the validity semantics crossing the boundary.

## 7. eIPC caregiver-dashboard boundary

The existing eIPC surface (`bci/include/eai_bci/eipc.h`, gated on
`EAI_EIPC_ENABLED`: `eai_bci_eipc_send_intent`,
`eai_bci_eipc_stream_signal`, `eai_bci_eipc_receive_command`) is the
caregiver/observability boundary. Contract points:

- The dashboard receives intent **with validity and reason**, plus
  device/pipeline status. It is a read-mostly observer: it must
  never be able to inject, edit, or replay an intent into the AAC
  path. Commands received over eIPC may configure (thresholds,
  scan rate) or stop the pipeline; they may not select.
- Raw signal streaming (`stream_signal`) is opt-in, off by default,
  and labeled as raw neural data wherever it lands; it is not
  required for the dashboard's status function.
- eIPC failure does not affect the AAC path: the keyboard keeps
  working (or stays safely paused) whether or not a dashboard is
  listening. Conversely, an invalid-intent state is reported over
  eIPC exactly as to the keyboard — the dashboard must never show
  a greener picture than the user gets.

## 8. What is NOT implemented or certified

Plainly, so no reader over-claims on this document's behalf:

- **Not implemented:** the validity/reason fields on
  `eai_bci_intent_t`, confidence-floor gating, staleness/quality
  gating in `pipeline.c`, classifier signature verification, the
  BLE HID output, and the caregiver dashboard. Today the pipeline
  decodes and executes output on every step; this contract is the
  specification those slices must meet, tested against the BIO1
  EoSim harness (electrode-fault / stale-data injection).
- **Not certified:** nothing here is a medical device, a certified
  AAC product, or evidence of clinical efficacy. No IEC 60601,
  IEC 62304, or ISO 14971 conformity is claimed; those standards are
  cited as the discipline this policy follows, not as audits passed.
- **Not a performance claim:** no accuracy, latency, or
  information-transfer-rate figure is stated or implied for any
  classifier, present or future.

## 9. Conformance checklist (for the implementing slices)

1. Validity + reason on the intent record; every consumer
   (output ops, observer, eIPC, HID) gated on it.
2. Each §5.1 trigger produces `invalid` with its reason and stops
   intent reporting; BIO1 fault injection covers at least
   `stale-data` and `electrode-fault`.
3. Signature failure at load ⇒ zero valid intents, no fallback.
4. No replay: last-intent, reconnect, and dashboard paths cannot
   re-emit a prior intent as new.
5. Dashboard cannot select; raw-signal streaming off by default.
