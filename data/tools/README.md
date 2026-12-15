# Bundled hash extractors

`bitlocker2hashcat.py` and `luks2hashcat.py` are from the hashcat project
(https://github.com/hashcat/hashcat), MIT-licensed. They turn an encrypted
drive's header into the `$bitlocker$` / `$luks$` hash that the
forgotten-passphrase recovery feature exports and that hashcat cracks.

They are shipped with DiskAnvil (and so onto the Live USB) because some
distributions do not install them on PATH. Installed to
`<datadir>/diskanvil/tools/`; the recovery code looks there as well as on PATH.
