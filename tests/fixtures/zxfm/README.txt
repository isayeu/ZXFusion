SIZE.PPM is the reviewed 576x126 crop of the ZXFM F9 information modal.
The fixture directory contains files of 100, 200 and 300 bytes (one nested),
so the modal must show SIZE: 600 BYTES. The crop sees the modal only, at the
fixed console position used by ZXFM.

    python3 scripts/test-zxfm-size-vm.py
    python3 scripts/test-zxfm-size-vm.py --update-golden
