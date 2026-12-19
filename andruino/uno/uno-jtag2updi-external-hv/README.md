# Experimental external-HV UPDI firmware

This isolated ATmega328P variant is based on the strict-source control-bus
master and adds compile-time external-HV/data/VDD switch controls. It is not
the verified strict master and must not replace its archived image.

On Android, invoke it through the Termux CLI's explicit experimental path:

```sh
andruino-flash flash-sketch --experimental-external-hv --platform nano \
  --usb-device "$NANO_USB" \
  /storage/emulated/0/Download/andruino/uno/uno-jtag2updi-external-hv/jtag2updi.ino
```

The CLI compiles in the Ubuntu proot and flashes through the Android USB
service. The control outputs and activation sequence are documented in
[`docs/EXTERNAL_HV_UPDI_EXPERIMENTAL.md`](../../../docs/EXTERNAL_HV_UPDI_EXPERIMENTAL.md).
The electrical switch circuit is not yet selected; this firmware has not been
hardware-tested. The Android/Ubuntu-proot build SHA-256, including explicit
ADC initialization for analog feedback, is
`04399a9e96b05e243baec975f73644705e7c1dfcc8d2ef38b65e4f830753666c`.
