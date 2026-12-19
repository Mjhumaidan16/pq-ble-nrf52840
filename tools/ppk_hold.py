"""Keep the PPK2 measuring (ampere-meter mode, DUT path on) so the peripheral nRF has
power, e.g. while flashing. Data is discarded. Stops when the file given as argv[1]
exists, or after argv[2] seconds (default 600)."""
import os
import sys
import time

sys.path.insert(0, str(__import__('pathlib').Path(__file__).resolve().parent / 'pylib'))
from ppk2_api.ppk2_api import PPK2_API

stop_file = sys.argv[1]
limit = float(sys.argv[2]) if len(sys.argv) > 2 else 600


def _watchdog():
    # get_data() can block; make sure the stop file or the time limit always ends the process
    import threading
    t0 = time.time()
    while not os.path.exists(stop_file) and time.time() - t0 < limit + 5:
        time.sleep(0.2)
    time.sleep(1.0)
    os._exit(0)


__import__('threading').Thread(target=_watchdog, daemon=True).start()
port = PPK2_API.list_devices()[0]
p = PPK2_API(port, timeout=1, write_timeout=1, exclusive=True)
p.get_modifiers()
p.use_ampere_meter()
p.set_source_voltage(3000)
p.toggle_DUT_power("ON")
p.start_measuring()
t0 = time.time()
print("holding", flush=True)
while not os.path.exists(stop_file) and time.time() - t0 < limit:
    p.get_data()
    time.sleep(0.01)
p.stop_measuring()
p.ser.close()
print("released", flush=True)
