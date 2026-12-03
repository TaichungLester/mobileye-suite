"""Code shared by the PC-side tools in this repository.

- can_log: parse CAN text logs (EyeCAN, candump, CSV) into CanFrame objects.
- gcan:    send frames through a GCAN / Guangcheng USBCAN-II (ControlCAN64.dll).

Scripts under tools/ make this package importable with:

    sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
"""
