import unittest

from hamfile.app import allowed_target
from hamfile.receiver import Receiver


class NetworkRangeTests(unittest.TestCase):
    def test_accepts_addresses_from_both_office_ranges(self):
        self.assertTrue(allowed_target("10.102.62.99"))
        self.assertTrue(allowed_target("10.102.162.100"))
        self.assertTrue(allowed_target("10.102.62.254"))
        self.assertTrue(allowed_target("10.102.162.1"))

    def test_rejects_addresses_outside_office_ranges(self):
        self.assertFalse(allowed_target("10.102.63.99"))
        self.assertFalse(allowed_target("10.102.163.100"))
        self.assertFalse(allowed_target("192.168.1.10"))
        self.assertFalse(allowed_target("not-an-ip"))

    def test_receiver_allowlist_accepts_both_cidrs(self):
        receiver = Receiver({"allowed_senders": "10.102.62.0/24,10.102.162.0/24"})
        self.assertTrue(receiver._ip_allowed("10.102.62.99"))
        self.assertTrue(receiver._ip_allowed("10.102.162.100"))
        self.assertFalse(receiver._ip_allowed("10.102.63.99"))


if __name__ == "__main__":
    unittest.main()
