import unittest

from hamfile.protocol import TransferError, proof, safe_name


class ProtocolTests(unittest.TestCase):
    def test_proof_is_stable_for_same_challenge(self):
        challenge = b"test-challenge"
        self.assertEqual(proof("a-long-shared-secret", challenge),
                         proof("a-long-shared-secret", challenge))

    def test_proof_changes_when_secret_changes(self):
        challenge = b"test-challenge"
        self.assertNotEqual(proof("secret-one", challenge),
                            proof("secret-two", challenge))

    def test_safe_name_removes_path_components(self):
        self.assertEqual(safe_name("../../report.txt"), "report.txt")

    def test_safe_name_rejects_empty_name(self):
        with self.assertRaises(TransferError):
            safe_name("../")

    def test_safe_name_removes_windows_invalid_characters(self):
        self.assertEqual(safe_name('report:final?.txt'), "report_final_.txt")


if __name__ == "__main__":
    unittest.main()
