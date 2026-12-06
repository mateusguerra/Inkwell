`uhid.ko` is the `uhid-4.1.15-lab126-476967-rex.ko` module from the
[kindle-hid-passthrough upstream release](https://github.com/zampierilucas/kindle-hid-passthrough/releases).
It was reported to load on the Paperwhite 4 (rex), kernel
`4.1.15-lab126`, firmware build `441761`, as well as its own build `476967`:
[upstream compatibility report](https://github.com/zampierilucas/kindle-hid-passthrough/issues/141).

The daemon only tries this module on kernel `4.1.15-lab126`. Other Kindle
kernels need their own compatible module.

SHA-256: `030bd003e10cd60041d88b8a55eb3afdf3e686cf5407388124531cf64e2280df`
