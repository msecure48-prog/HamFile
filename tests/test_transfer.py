import os
import tempfile
import unittest
from unittest.mock import patch

from hamfile.receiver import Receiver
from hamfile.sender import send_to_host, check_connection


class TransferIntegrationTests(unittest.TestCase):
    def test_sends_file_between_sender_and_receiver(self):
        with tempfile.TemporaryDirectory() as temp_dir:
            receive_dir = os.path.join(temp_dir, "received")
            source = os.path.join(temp_dir, "sample.txt")
            expected = b"HamFile integration transfer test\n" * 2048
            with open(source, "wb") as stream:
                stream.write(expected)

            config = {
                "port": 0,
                "receive_dir": receive_dir,
                "shared_secret": "integration-test-secret-123456",
                "allowed_senders": "127.0.0.1/32",
                "max_file_mb": 10,
            }
            def approve_request(message):
                if isinstance(message, dict) and message.get("type") == "incoming_request":
                    approval = message["approval"]
                    approval["accepted"] = True
                    approval["selected_indices"] = [0]
                    approval["event"].set()

            receiver = Receiver(config, notify=approve_request)
            with patch("hamfile.receiver.add_history"), patch("hamfile.sender.add_history"):
                receiver.start()
                try:
                    actual_port = receiver.server.getsockname()[1]
                    result = send_to_host("127.0.0.1", actual_port, [source],
                                          config["shared_secret"])
                    self.assertEqual(result, [("sample.txt", len(expected))])
                    received_path = os.path.join(receive_dir, "sample.txt")
                    with open(received_path, "rb") as stream:
                        self.assertEqual(stream.read(), expected)
                finally:
                    receiver.stop()

    def test_rejects_wrong_shared_secret(self):
        with tempfile.TemporaryDirectory() as temp_dir:
            config = {
                "port": 0,
                "receive_dir": temp_dir,
                "shared_secret": "right-secret-123456789",
                "allowed_senders": "127.0.0.1/32",
                "max_file_mb": 10,
            }
            receiver = Receiver(config)
            with patch("hamfile.receiver.add_history"), patch("hamfile.sender.add_history"):
                receiver.start()
                try:
                    actual_port = receiver.server.getsockname()[1]
                    source = os.path.join(temp_dir, "sample.txt")
                    with open(source, "wb") as stream:
                        stream.write(b"test")
                    result = send_to_host("127.0.0.1", actual_port, [source],
                                          "wrong-secret-123456789")
                    self.fail("Expected authentication failure, got: {}".format(result))
                except Exception as exc:
                    self.assertIn("رمز مشترک نادرست", str(exc))
                finally:
                    receiver.stop()


    def test_authenticated_connection_check(self):
        with tempfile.TemporaryDirectory() as temp_dir:
            config = {
                "port": 0,
                "receive_dir": temp_dir,
                "shared_secret": "connection-check-secret-123456",
                "allowed_senders": "127.0.0.1/32",
                "max_file_mb": 10,
            }
            receiver = Receiver(config)
            with patch("hamfile.receiver.add_history"):
                receiver.start()
                try:
                    actual_port = receiver.server.getsockname()[1]
                    self.assertTrue(check_connection("127.0.0.1", actual_port,
                                                      config["shared_secret"]))
                finally:
                    receiver.stop()


if __name__ == "__main__":
    unittest.main()
