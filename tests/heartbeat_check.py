import sys
import unittest
from pathlib import Path
from unittest.mock import Mock, patch
from urllib.error import HTTPError

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "scripts"))
from heartbeat import Heartbeat


class HeartbeatTests(unittest.TestCase):
    @patch("heartbeat.time.monotonic")
    def test_backoff_and_recovery(self, clock):
        heartbeat = Heartbeat()
        send = Mock(side_effect=[TimeoutError(), ConnectionResetError(), {}, {}])
        messages = []
        for now in [0, 1, 2, 4, 6, 8]:
            clock.return_value = now
            heartbeat.tick(send, messages.append)
        self.assertEqual(send.call_count, 4)
        self.assertEqual(heartbeat.failures, 0)
        self.assertIn("recovered after 2", messages[-1])

    @patch("heartbeat.time.monotonic")
    def test_extended_outage(self, clock):
        heartbeat = Heartbeat()
        send = Mock(side_effect=TimeoutError())
        for i in range(12):
            clock.return_value = heartbeat.next_attempt
            heartbeat.tick(send, lambda _: None)
            self.assertLessEqual(heartbeat.next_attempt - clock.return_value, 30)
        self.assertEqual(heartbeat.failures, 12)
        self.assertEqual(heartbeat.next_attempt - clock.return_value, 30)

    @patch("heartbeat.time.monotonic", return_value=0)
    def test_rate_limit_and_redaction(self, clock):
        heartbeat = Heartbeat()
        messages = []
        send = Mock(side_effect=HTTPError("private-url", 429, "secret", {}, None))
        heartbeat.tick(send, messages.append)
        self.assertEqual(heartbeat.next_attempt, 30)
        self.assertEqual(messages, ["heartbeat unavailable: HTTP 429, retry in 30s"])


if __name__ == "__main__":
    unittest.main()
