# SPDX-License-Identifier: BUSL-1.1
# docs/Scenario-rationale.md

import shutil
import sys
import tempfile
import unittest
from pathlib import Path

sys.dont_write_bytecode = True
sys.path.insert(0, str(Path(__file__).resolve().parent))
import events_check  # noqa: E402


def line(text, target="og_brawler::cpp"):
    return "1000.000000 10.000000 INFO  %s | %s" % (target, text)


def death(sim, tick):
    return line("[Ringout.death] id=%d tick=%d tick=%d height=0.9 killPlaneHeight=1.0 respawnAtTick=%d" % (
        sim, tick, tick, tick + 120))


def respawn(sim, tick):
    return line("[Ringout.respawn] id=%d tick=%d tick=%d slot=0 to=(1, 2, 3)" % (sim, tick, tick))


def hit(sim, tick):
    return line("[Machine.transition] id=%d tick=%d Idle -> HitFlinch (inbound hit, reaction=0 dwell=0.7200)" % (
        sim, tick))


def event(kind, sim, tick, state, was_predicted=0, observed=None):
    return line("[OgBevy.Event] tick=%d kind=%s id=%d other=0 state=%s was_predicted=%d observed=%d world=(1,2,3)" % (
        tick, kind, sim, state, was_predicted, tick if observed is None else observed), "bevy_og_brawler")


def command(text):
    return line("[OgbCapi.Command] %s" % text)


SERVER = [death(1, 400), event("ringout_death", 1, 400, "confirmed"), hit(2, 406), event("hit", 2, 406, "confirmed"),
          respawn(1, 520), event("respawn", 1, 520, "confirmed")]
CLIENT = [death(1, 400), death(1, 400), event("ringout_death", 1, 400, "predicted"),
          event("ringout_death", 1, 400, "confirmed", 1), event("hit", 2, 409, "predicted"),
          event("hit", 2, 406, "confirmed"), event("hit", 2, 409, "never_confirmed", 1, 422),
          event("respawn", 1, 520, "predicted", 0, 600)]
MATCH = [command("start_match connected=2"), command("spawned conn=1 index=0 id=1"),
         command("spawned conn=2 index=0 id=2"), command("stop_match spawned=2"),
         command("despawned conn=1 index=0 id=1 why=stop_match"), command("despawned conn=2 index=0 id=2 why=stop_match"),
         command("start_match connected=2"), command("spawned conn=1 index=0 id=1"),
         command("spawned conn=2 index=0 id=2"), line("[OgBevy.Command] StartMatch ok", "bevy_og_brawler")]


class EventsCheckTest(unittest.TestCase):
    def setUp(self):
        self.dir = Path(tempfile.mkdtemp())

    def tearDown(self):
        shutil.rmtree(self.dir)

    def run_check(self, server, clients, match=False):
        (self.dir / "server.log").write_text("\n".join(server) + "\n", encoding="utf-8")
        for role, lines in clients.items():
            (self.dir / ("%s.log" % role)).write_text("\n".join(lines) + "\n", encoding="utf-8")
        report, _ = events_check.check_run(self.dir, match)
        return {name: ok for name, ok, _ in report.results}

    def test_a_run_whose_every_logged_transition_has_one_confirmed_event_passes(self):
        results = self.run_check(SERVER, {"client1": CLIENT})
        self.assertTrue(all(results.values()), results)
        self.assertIn("client1:relogged_once", results)

    def test_a_dropped_event_fails(self):
        results = self.run_check([text for text in SERVER if "kind=ringout_death" not in text], {})
        self.assertFalse(results["server:ringout_death"])
        self.assertTrue(results["server:hit"])

    def test_a_doubled_event_and_an_unlogged_event_fail(self):
        doubled = SERVER + [event("respawn", 1, 520, "confirmed")]
        self.assertFalse(self.run_check(doubled, {})["server:respawn"])
        unlogged = SERVER + [event("hit", 2, 700, "confirmed")]
        self.assertFalse(self.run_check(unlogged, {})["server:hit"])

    def test_a_server_event_that_is_not_plainly_confirmed_fails(self):
        self.assertFalse(self.run_check(SERVER + [event("hit", 2, 406, "predicted")], {})["server:all_confirmed"])

    def test_a_prediction_the_server_never_logged_confirmed_on_a_client_fails(self):
        wrongly = CLIENT + [event("hit", 2, 409, "confirmed", 1)]
        results = self.run_check(SERVER, {"client1": wrongly})
        self.assertFalse(results["client1:confirmed_by_server"])

    def test_an_unflagged_prediction_the_server_never_logged_fails_once_the_stream_has_passed_it(self):
        unflagged = [text for text in CLIENT if "state=never_confirmed" not in text]
        self.assertFalse(self.run_check(SERVER, {"client1": unflagged})["client1:unconfirmed_flagged"])
        recent = [event("hit", 2, 590, "predicted", 0, 600)]
        self.assertTrue(self.run_check(SERVER, {"client1": CLIENT + recent})["client1:unconfirmed_flagged"])

    def test_a_relogged_transition_with_a_repeated_record_fails(self):
        repeated = CLIENT + [event("ringout_death", 1, 400, "predicted")]
        results = self.run_check(SERVER, {"client1": repeated})
        self.assertFalse(results["client1:relogged_once"])
        self.assertFalse(results["client1:one_record_per_state"])

    def test_the_host_match_round_trip_passes_and_a_missing_stop_fails(self):
        self.assertTrue(all(self.run_check(MATCH, {}, True).values()))
        no_stop = [text for text in MATCH if "stop_match" not in text and "why=stop_match" not in text]
        results = self.run_check(no_stop, {}, True)
        self.assertFalse(results["server:match_round_trip"])
        self.assertFalse(results["server:stop_despawns"])
        refused = MATCH + [line("[OgBevy.Command] StopMatch refused: BadState", "bevy_og_brawler")]
        self.assertFalse(self.run_check(refused, {}, True)["server:commands_ok"])


if __name__ == "__main__":
    unittest.main()
