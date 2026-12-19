"""Put the PPK2 in ampere-meter mode and close its DUT path, so the peripheral nRF
(SB40 cut) gets power through the PPK2. Leaves the path on when it exits."""
import sys
import time

sys.path.insert(0, str(__import__('pathlib').Path(__file__).resolve().parent / 'pylib'))
from ppk2_api.ppk2_api import PPK2_API

devs = PPK2_API.list_devices()
if not devs:
    sys.exit("PPK2 not found")
port = devs[0] if isinstance(devs[0], str) else devs[0][0]
p = PPK2_API(port, timeout=1, write_timeout=1, exclusive=True)
p.get_modifiers()
p.use_ampere_meter()
p.set_source_voltage(int(float(sys.argv[1]) * 1000) if len(sys.argv) > 1 else 3000)
p.toggle_DUT_power("ON")
time.sleep(0.3)
p.ser.close()
print(f"PPK2 {port}: ampere-meter mode, DUT path ON")
