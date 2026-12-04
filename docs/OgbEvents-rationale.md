<!-- SPDX-License-Identifier: BUSL-1.1 -->
# Gameplay events: `ogb_peer_poll_events` and `cpp/capi/OgbEvents.h` (task 29)

A host that is not Unreal needs to know when a brawler fell off the arena, came back, or was hit, to play a sound, keep
a score or place a marker. og-brawler logs these transitions (`[Ringout.death]`, `[Ringout.respawn]`,
`[Machine.transition] ... -> HitFlinch`) but publishes no event stream, and task 29 changes no core library. The C ABI
therefore reads each transition back from the brawler's own state after every simulation tick, keys it by
(tick, kind, simId), and tells a client's host which events the authority has confirmed. Guards: `OgbEvents-guards.md`;
the C ABI's are `OgbCapi-guards.md` G-30 and G-31. The match commands of the same task are in `OgbCapi-rationale.md`
§16.

## 1. The ABI (additive, version 0)

- **`ogb_event`**, 64 bytes, aligned to 8: `tick`, `kind`, `sim_id`, `other_id`, `confirmed`, `flags`, `local[3]` (f32),
  `observed_tick`, `world[3]` (f64). `kind` is `OGB_EVENT_RINGOUT_DEATH` (1), `OGB_EVENT_RESPAWN` (2) or `OGB_EVENT_HIT`
  (3). `confirmed` is `OGB_EVENT_PREDICTED` (0), `OGB_EVENT_CONFIRMED` (1) or `OGB_EVENT_NEVER_CONFIRMED` (2). `flags`
  has `OGB_EVENT_WAS_PREDICTED` when the record resolves a prediction this peer reported earlier.
- **`tick`** is the simulation tick the transition happened on, the tick og-brawler's line for it prints. `observed_tick`
  is the tick of the state it was first read from; `local` is the brawler's position in that state, in the simulation
  frame, and `world` is `local` plus the peer's anchor in double (G-30). A death is read on its own tick on the
  authority, so its position is the first one below the kill plane.
- **`ogb_peer_poll_events(peer, out, element_size, capacity, out_count)`** pops up to `capacity` records, oldest first,
  in the list convention of the other `ogb_peer_*` lists. A capacity of 0 counts the queued records and pops none.
  Records are queued by `ogb_peer_frame`, so a host polls after its frame.
- **`other_id`** is 0 for every kind in version 0 (§6).

## 2. Where the events are read

`StreamingWorldHost::afterRunTick_Step` is og-sim's hook after each tick the runner runs, live or resimulated, on the
thread that steps. `BrawlerBevyTraits` overrides it to call a `StepTap`; the host builds its traits itself, so the peer
hands its tap over through `t_capturingTap`, set around the host's construction on the frame thread. The tap calls
`observeStep_Step`, which:

- derives every brawler in the runtime's storage, at `TickOutcome::tick`: on the authority into the authority list, on a
  client into the predicted list (G-31), where a hit is read only from the state of its own tick (§3.1, G-05);
- on a client, reads each brawler's synced correction state, the newest authority state the client holds, and derives it
  into the authority list, once per new authority tick (`streamRead`), and notes that tick as the brawler's stream;
- posts the batch to the peer's `Inbox`, a mutex-guarded list the frame thread takes.

`serviceEvents`, on the frame thread in `ogb_peer_frame`, takes the inbox, applies it to the `Ledger` (§4), resolves,
forgets leavers and prunes. At stop it runs once more without forgetting, so a host that polls after
`ogb_peer_stop` still reads the last ticks.

## 3. One state, three events

Each event is read from one state, not from a pair of states, so a resimulation that runs the same tick again reads the
same event, and a client that reads only every few authority states still reads each one.

- **Death.** og-brawler sets `respawnAtTick` to the death tick plus `respawnDelayTicks` and marks the brawler dead. While
  dead, the death tick is `respawnAtTick − respawnDelayTicks`, read from the runtime's static data at session start.
- **Respawn.** At `respawnAtTick` og-brawler clears the dead flag and keeps `respawnAtTick`. While alive and less than
  `respawnDelayTicks` after it, the respawn tick is `respawnAtTick`.
- **Hit.** While `HitFlinch`, an authority state's hit tick is the state's tick less the time in the state in ticks; a
  client's own state reports a hit only on the hit's own tick (§3.1).

### 3.1 The hit tick: from the time in the flinch on the authority, from the hit's own state on a client ∴D-01

`DAttackMachineSimulation` adds the step's `deltaTime` to `m_timeInCurrentState` at the top of `integrate3` and zeroes it
on the transition to `HitFlinch` later in the same integrate, so the state of the hit's own tick holds exactly 0.

- **The authority** steps only `Normal` steps: each tick adds one `1/60` s. A hit's tick is the state's tick less the time
  in the flinch in ticks, rounded. Rounding absorbs the float sum's drift, which can land just below `k/60`; a floor
  would read such a hit one tick late. The correction states a client reads are the authority's states, so the
  expression holds for them, and a client can confirm a hit from any authority state of the flinch.
- **A client's own steps** do not keep that ratio. og-sim's prediction clock also takes `Stall` steps (the tick does not
  advance) and `Skip` steps (the tick jumps by more than one), and both keep one step's dt so that timers keep running
  (`SimulationManager.h`, the `Stall`/`Skip` wrappers). After a `Stall` the expression reads the hit one tick earlier;
  after a `Skip`, later. Each is a new key, so in round 1 one predicted hit became several `PREDICTED` and
  `NEVER_CONFIRMED` records; task 81 measured 10 `Stall` integrations inside one flinch. So a client reports a hit only
  from the state whose time is 0, at that state's tick (G-05). A `Stall` that integrates the same tick label again reads
  dt and reports nothing. A resimulation that runs the hit's tick again reads 0 again: the same key. A hit on a `Skip`
  step is read at the tick the step lands on.
- **Deaths and respawns** are read from `respawnAtTick`, an absolute tick in the state, so neither step kind moves them.
- A re-hit during the flinch zeroes the time again and reads as a new hit at its own tick, on both paths. A change to
  the tick rate, to where the time is added or zeroed, or to the clock's step kinds changes these rules. og-brawler
  keeping the hit's tick in its state would replace both (§6).

## 4. The ledger

The ledger holds one entry per `EventKey` (tick, kind, simId); a `static_assert` checks that its order tells each field
apart. An entry is `Predicted`, `Confirmed` or `NeverConfirmed`.

- **Predicted.** A predicted observation with a new key queues a `PREDICTED` record; any later observation of the same
  key queues nothing (G-01). A client re-reads a death for two seconds of states and in every resimulation; it is
  reported once.
- **Confirmed.** An authority observation with a new key queues `CONFIRMED`. With a `Predicted` entry it queues
  `CONFIRMED` with `OGB_EVENT_WAS_PREDICTED`, the record carrying the first observation's position and tick. A
  `Confirmed` entry queues nothing. On the authority every record is a plain `CONFIRMED`.
- **Never confirmed.** On a client, a `Predicted` entry resolves `NEVER_CONFIRMED` once its brawler's authority stream is
  more than 12 ticks (`kEventResolveTicks`) past the event's tick (G-02). A death or a respawn stays derivable from
  every authority state for `respawnDelayTicks` ticks, and a hit for its flinch; a `static_assert` keeps the tolerance
  below og-brawler's default flinch (`kHitFlinchDuration`). So when the client read a state of the brawler within the
  tolerance after the event's tick, that state shows the event if the authority had it. A client that read none there
  (a gap, §6) resolves the prediction all the same. A routed reaction carries its own dwell; the duel's is 0.72 s.
  An authority observation that arrives after the resolution still queues `CONFIRMED`; the ledger counts these, and
  `serviceEvents` warns.
- **Order.** Within a batch, predictions are recorded first, then authority observations, then stream ticks (G-03).
- **Leavers.** A brawler that was listed as registered and is no longer has its pending predictions resolved
  `NEVER_CONFIRMED` and its keys forgotten (G-04).
- **Pruning.** A decided entry is forgotten once its brawler's newest observed tick is 1200 ticks (`kMemoryTicks`) past
  it, well after any state can derive it again.
- **Bounds.** The inbox keeps at most 4096 observations per list between frames and the queue at most 1024 records; a
  `static_assert` keeps the queue within the inbox. On overflow the inbox drops the newest and the queue the oldest,
  and `serviceEvents` logs `[Warning][OgbCapi.Event]` with the count. A host that polls every frame never reaches them.
- **The log.** Every queued record is also logged as `[OgbCapi.Event] tick= kind= id= other= state= was_predicted=
  observed= local=(...)`, through the ledger's `onRecord`.

## 5. The tests

`OgbEventsTest.cpp` tests the ledger and the derivation alone: re-observation, an authority-only event, the order of a
batch, never-confirmed resolution, leavers, the queue bound, pruning, the three derivations from one state, a client's
hit across a `Stall` step, and the authority's rounding.
`OgbEventsSessionTest.cpp` runs a real server: every `[Ringout.death]` and `[Ringout.respawn]` line it logs has exactly
one `CONFIRMED` event with the same tick and id, and the match test checks that a client's confirmed deaths are the
server's, each once, and at least one was predicted first. The scenario check `tools/scenario/events_check.py` holds the
same rules against the stand-in's logs (`Scenario-rationale.md` §10).

## 6. What version 0 leaves out, and what the core libraries would need

- **The other brawler.** The victim's state holds the hit's reaction, not its source, so `other_id` is 0. An attacker id
  needs og-brawler to keep the hit's source in the victim's state, or to publish the hit.
- **A published event stream.** og-brawler's transitions reach the C ABI only as log lines; this task reads them back
  from state. A core stream (og-brawler's own hook at the transition, with its tick) would replace §3 and carry the
  attacker.
- **A late joiner.** A client that joins while a brawler is dead reads that death from the first authority state it
  holds, and reports it `CONFIRMED` though it happened before the join.
- **A gap in the stream.** A client holds only the newest authority state of each brawler. If it reads none while an
  event stays derivable (a hit's flinch; a respawn until the next death; a death for the respawn delay), it cannot see
  the authority's event, and its prediction of it resolves `NEVER_CONFIRMED` though the server logged it. A stall of the
  client's own frame does this: in the stall test a respawn predicted just before a 0.7 s stall resolved
  `NEVER_CONFIRMED`, because the first state read after the stall already showed the next death. `events_check.py`
  reports these (`flagged though the server logged them`). Resolving only with a state read inside the tolerance
  would leave such a prediction undecided, which needs a third outcome in the ABI (an "unverified" flag); version 0
  has none.

## 7. Rework 1 (review F1–F4)

- **F1, a client's hit across `Stall` and `Skip` steps.** `derive` takes the observation's `Source`; a client's own
  states report a hit only from the state of its own tick (§3.1, G-05). Authority states keep the rounded derivation,
  pinned by a fixture whose float time lands just below `3/60`.
- **F2, the stream's wiring.** `OgbEvents.AStalledClientsPredictionTheServerNeverHadIsFlaggedByTheStreamAndADespawnFreesTheSeat`
  stalls the client's frame for 0.7 s just after it predicted its own respawn. The FrameBounded step worker stops with
  the frame, the clock hard-resyncs (`[TimeResync.Wipe]`), and the falling brawler's death lands on a relabelled tick
  the server never had. That prediction must resolve `NEVER_CONFIRMED` while the brawler stays registered, so only the
  brawler's authority stream can resolve it (G-02). Any never-confirmed key the server did have must lie within a
  stall's window (§6). A client's first predicted death after its join can also land on a tick the server never had,
  because the join's clock recentre relabels it; the test does not count on that.
- **F3, a successful despawn.** The same test then despawns the connection (`why=despawn`), waits for its brawler to
  leave the server and the client, and spawns it again into the freed seat of a one-seat server.
- **F4.** The stand-in's script usage message wraps like the lines around it.
