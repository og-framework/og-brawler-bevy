<!-- SPDX-License-Identifier: BUSL-1.1 -->
# The gameplay events' guards

Prohibitions for `cpp/capi/OgbEvents.h`. The C ABI's own event guards (the step tap's routing, the world position) are
in `OgbCapi-guards.md` (G-30, G-31). Each has a tag at its site. Ids are never reused.

## G-01 — a predicted observation queues a record only when its key is new

- **Site:** `cpp/capi/OgbEvents.h`, `Ledger::predicted`, the `try_emplace`.
- **Prohibition:** do not queue a predicted record for a key the ledger already holds, in any status, and do not
  overwrite the entry (`insert_or_assign`, `operator[]`).
- **Consequence:** a death stays derivable from every state for `respawnDelayTicks` ticks, a hit for its whole flinch,
  and a client derives every step it runs again in a resimulation. Each of those reads observes the same (tick, kind,
  simId). Queued each time, a client logs one death as tens of predicted events; overwriting the entry also loses its
  `Confirmed` or `NeverConfirmed` status, so the next authority read confirms it again.
- **Seen failing:** poison P1 (task 29): queue a predicted record for every observation.
  `OgbEvents.ATransitionReobservedOnEveryResimYieldsExactlyOneRecordPerStream` and
  `OgbEvents.AnAuthorityOnlyEventIsConfirmedOnceAndNeverFlaggedPredicted` fail.
- **What breaks if it moves:** the key is `EventKey`; a key without one of its fields is caught at compile time by the
  `static_assert` that follows it.

## G-02 — a prediction resolves never-confirmed only once its brawler's authority stream has passed it

- **Site:** `cpp/capi/OgbEvents.h`, `Ledger::resolve`, the test of the brawler's stream tick.
- **Prohibition:** do not resolve a predicted entry `NEVER_CONFIRMED` while its brawler has no authority stream, or while
  that stream is at or below the event's tick plus the tolerance; do not measure it against the client's own newest
  tick, which runs ahead of the authority by the prediction lead.
- **Consequence:** resolved early, a prediction the authority confirms a few ticks later is first reported
  `NEVER_CONFIRMED` and then `CONFIRMED`: a host that acted on the first record (it removed a death marker) acts twice.
  The ledger counts these, and `[Warning][OgbCapi.Event] ... confirmed after they were resolved never_confirmed` logs
  them.
- **Seen failing:** poison P7 (task 29): `<` for `<=`, resolving at tick + 12.
  `OgbEvents.APredictedEventTheAuthorityNeverShowsResolvesNeverConfirmedAndIsNeverConfirmed` fails; it checks that
  nothing resolves while the stream is at or below tick + 12, and that `confirmedAfterDecision` stays 0. The stream's
  wiring (rework 1): the reviewer's R1 (`readAuthorityStream_Step` pushes no stream tick) and R2 (`serviceEvents` never
  calls `resolve`) make
  `OgbEvents.AStalledClientsPredictionTheServerNeverHadIsFlaggedByTheStreamAndADespawnFreesTheSeat` fail: the death the
  stalled client predicted on a tick the server never had is not flagged before the despawn.
- **What breaks if it moves:** the stream is written by `streamAt`, from the authority states a client reads after each
  step; `apply` writes it after the observations of the same batch (G-03).

## G-03 — a batch's predictions are recorded before its authority observations

- **Site:** `cpp/capi/OgbEvents.h`, `Ledger::apply`, the predicted loop.
- **Prohibition:** do not record a batch's authority observations, or its stream ticks, before its predicted
  observations.
- **Consequence:** a client reads its own prediction and the authority's state in the same step. If the authority is
  recorded first, an event the client predicted is reported `CONFIRMED` without `OGB_EVENT_WAS_PREDICTED`, and its
  predicted record is never queued: the host misses the prediction and never learns it was right. With the stream
  first, a prediction can resolve before the observation that confirms it is read.
- **Seen failing:** poison P5 (task 29): the authority loop first.
  `OgbEvents.AStepsPredictionIsRecordedBeforeTheAuthorityStateThatConfirmsIt` fails.
- **What breaks if it moves:** the inbox keeps the three lists apart for the whole frame, so the order is the order of
  the loops here, not of the steps.

## G-04 — only a brawler that was listed and is listed no longer is forgotten

- **Site:** `cpp/capi/OgbEvents.h`, `Ledger::forgetLeavers`, the `forgetUnlisted` call.
- **Prohibition:** do not forget a brawler that the previous call did not list, and do not forget by the current list
  alone.
- **Consequence:** a client's step thread can observe a brawler before the frame thread lists it as registered. Forgotten
  on the current list alone, that brawler's fresh predictions resolve `NEVER_CONFIRMED` at once, and its keys are
  forgotten, so the next read of the same state queues the prediction again.
- **Seen failing:** poison P6 (task 29): forget by the current list alone.
  `OgbEvents.APendingPredictionOfABrawlerThatLeavesResolvesNeverConfirmed` fails: id 7, observed but never listed,
  must keep its prediction.
- **What breaks if it moves:** the C ABI calls it from `serviceEvents` with the registered ids, once a frame while the
  session runs; it does not call it at stop, where the registry is being torn down.

## G-05 — a client reports a hit only from the state of the hit's own tick

- **Site:** `cpp/capi/OgbEvents.h`, `derive`, the `Source::Predicted` branch.
- **Prohibition:** do not derive a predicted hit's tick from the time in the flinch (the authority's expression, D-01);
  report a predicted hit only from a state whose `m_timeInCurrentState` is 0, at the state's own tick. Do not pass
  `Source::Authority` for a client's own storage.
- **Consequence:** a client's prediction clock takes `Stall` steps (no new tick) and `Skip` steps (several ticks), each
  with one step's dt, so the time in the flinch stops counting ticks. Each `Stall` during a flinch then reads the hit one
  tick earlier, a new key: one predicted hit becomes several `PREDICTED` records and as many `NEVER_CONFIRMED` ones
  beside the one the authority confirms.
- **Seen failing:** poison F1o (rework 1): the predicted branch off, the code of round 1.
  `OgbEvents.AClientReportsAHitOnlyFromItsOwnTicksStateSoAStallStepAddsNoKey` fails (two records, the second at tick
  T − 1), and `OgbEvents.AnAuthorityStateGivesItsHitsTickByRoundingTheTimeInTheFlinch` fails (a mid-flinch state reports
  a predicted hit).
- **What breaks if it moves:** og-brawler zeroes the time on the transition to `HitFlinch` after it adds the step's
  `deltaTime` in the same integrate (`DAttackMachineSimulation.h`, `integrate3`); a transition before the addition would
  leave the hit's own state at dt and silence every predicted hit.
