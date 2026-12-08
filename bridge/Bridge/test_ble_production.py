import ipaddress
import unittest

import bridge


class TransportModeTest(unittest.TestCase):
    def test_ble_default_is_loopback_only(self):
        self.assertIsNone(bridge.validate_transport('ble', False, None))
        self.assertIsNone(bridge.validate_transport('ble', False, ipaddress.ip_address('127.0.0.1')))

    def test_ble_rejects_lan_data_publishing(self):
        self.assertIn('LAN', bridge.validate_transport('ble', True, None))

    def test_ble_rejects_non_loopback_bind(self):
        error = bridge.validate_transport('ble', False, ipaddress.ip_address('192.168.1.10'))
        self.assertIn('loopback', error)

    def test_http_fallback_allows_lan(self):
        self.assertIsNone(bridge.validate_transport('http', True, ipaddress.ip_address('192.168.1.10')))
        self.assertIsNone(bridge.validate_transport('http', False, None))

    def test_unknown_mode_is_rejected(self):
        self.assertIn('ble or http', bridge.validate_transport('both', False, None))


if __name__ == '__main__':
    unittest.main()
