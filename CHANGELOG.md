# Changelog

## 0.5.5
- Recover a Forgotten Passphrase, in a locked encrypted volume's menu: for someone shut out of their own drive. After ticking that the drive is theirs, they try candidate passphrases against it — guesses they half-remember (with near-misses of each: capitals, a digit or symbol on the end, the usual letter-for-symbol swaps), a word list of their own or the built-in common one (rockyou, shipped on the drive so there's nothing to download), or a pattern. LUKS, VeraCrypt/TrueCrypt and BitLocker. The drive is only ever read, never written, and nothing leaves the computer; it can find a weak or half-remembered passphrase, not break a strong one. Stop ends the whole run at once — the workers quit and the fans settle, instead of grinding on in the background. A slider picks how hard it works the processor (one core, half, or all). "Show the hash" copies the drive's hash out so a faster machine with your own tools can take over
- The same recovery on Windows, not only Linux: DiskAnvil carries its own in-process engine (OpenSSL, no cryptsetup or kernel device-mapper), so the Windows app does the work itself when run as administrator — LUKS (LUKS2's Argon2 included), BitLocker, and VeraCrypt (AES). On Linux and DiskAnvil Live a run can also go through cryptsetup, or crack the header's hash with John the Ripper or hashcat (GPU); the rescue image carries john, hashcat and the hash extractors
- Remove Encryption, in a drive's menu: turn a drive of yours back into a plain, unencrypted one while keeping your files. On Linux it decrypts a LUKS drive in place (cryptsetup reencrypt); on Windows it turns BitLocker off with Windows' own manage-bde, showing how far along it is. It rewrites the whole drive, so it's slow and asks you to confirm you have a backup first
- Optional Components (Tools menu, Linux): one place that lists the features which lean on another program — recovering a passphrase (hashcat, john), Try Starting It (qemu), Make a Windows USB (wimlib), look-only add-ons (bubblewrap), ffmpeg, fwupd, x11vnc, dnsmasq, paccache — each showing whether its tool is installed. Tick the ones you want and DiskAnvil installs them through the system's package manager (pacman, apt, dnf or zypper, found automatically), as root the usual way (DiskAnvil Live's sudo, or pkexec on a PC). Where DiskAnvil has no package name for the manager, it shows the program to install by hand. On DiskAnvil Live these tools are already on the stick
- The Windows installer is now a single diskanvilsetup-&lt;version&gt;.exe (Inno Setup) with a Components page, so you tick which optional parts to install and can re-run it later to add or remove them
- DiskAnvil Live now runs as root, so recovery and other tools that read a drive directly need no extra step; the stick also carries the rockyou word list and the hash extractor scripts
- Builds on a machine without OpenSSL installed still run: the OpenSSL libraries ship inside the Windows build and in the Flatpak runtime

## 0.5.4
- DiskAnvil builds with OpenSSL 4, which Arch has now. Before, building it there (the PKGBUILD too) stopped with "invalid conversion from const X509_NAME*"

## 0.5.3
- Find Lost Files' viewer has the same icons as DiskAnvil. In its sandbox it couldn't read the desktop's icon theme (KDE keeps it in the home folder), so on a dark theme its toolbar had dark icons that were hard to see
- Try a Repair First: throwing the stand-in away waits until nothing has it open. Before, it could stay behind when udev or UDisks were still looking at it
- Putting back an MBR (Change Partition Table to MBR, Recover Partitions) clears the old GPT that was on the drive, its headers and partition lists. Left there, Windows read the drive as both and kept its partitions offline and hidden, even after a restart. Undo also works when the system mounted the new table's partitions by itself, as Windows does
- Health history: a point a day for each drive (temperature, replaced, waiting and unreadable sectors, cable errors, wear, media errors, data written), shown as graphs in Disk Health, History. An optional daily check, off until it's ticked there, runs `diskanvil --health-check` from a systemd user timer (Linux) or a scheduled task (Windows) and says so when a drive got worse (a desktop notification on Linux, a window in front on Windows, whose tray messages don't show for programs without a Start menu ID). On Windows the task also runs on battery and catches up on a day the PC was off. DiskAnvil Live keeps the history too (on the stick with Keep my changes, until it's turned off without); the daily check is for a PC, since Live only runs while it's started
- Scan for Bad Sectors gets past a bad patch: it jumps ahead in growing steps (1 MiB up to 256 MiB), reaches the end, then goes back over what it skipped from the far end of each part, so every sector is still read once. The time left comes from the last 30 seconds' speed instead of the average since the start
- Change Partition Table to GPT / to MBR (Action menu and the drive's menu): in place, every partition kept where it is with what's in it. It says first what changes (kinds, numbers, partitions MBR has no room for, how the drive starts) and refuses what can't be done (more than four partitions or past 2 TiB on MBR, a partition where GPT's tables go). The old table is kept, and Undo puts it back
- Drag and drop on DiskAnvil Live: its Files window takes files dropped on it (copied, or moved with Shift; never onto a drive that can't be changed) and gives the files themselves when they're dragged out, so files from Find Lost Files can be dropped where they should go. The shell shows what a program is dragging at the pointer, and its self-test drags between two programs' windows
- Find Lost Files shows how whole each file looks with a dot next to it (green likely intact, amber partial, red damaged), in its tooltip and at the top of its details
- Find Lost Files lists each file once: one found by what's in it and then again in a folder or file record a format left takes the found name and folder in the same row, and a file the file system only has the name of takes the contents of the file found with exactly its size and kind
- Find Lost Files reads ext4's journal: it keeps older copies of file records from before a file was deleted (with its size and where its pieces are) and of folder blocks (with names), so deleted ext4 files come back by name and whole, in the folder they were in. Linux now wipes a deleted file's folder entry, so the journal is where the name still is
- Find Lost Files reads more of NTFS: after a quick format, the old file records past the new MFT give files back with their names, folders, dates and contents (small files are kept inside the record); and the names, sizes and dates of deleted files whose records went to other files come from what's left in folders' indexes and in NTFS's log file
- Find Lost Files puts fragmented films and photos back together. A film's index lists where every frame goes and how big it is, so where the frames stop being right, the piece where they carry on is found on the drive (MP4, MOV, H.264 and H.265); a JPEG is decoded on from where it breaks off, and a piece only counts when the picture then ends exactly where it should. Files whose kind only gives a length (PSD, TIFF, films, Office 97...) are still looked inside, so a fragmented one can't hide other files
- Find Lost Files knows 27 more kinds of file by what's in them, each measured to its real end (ICO, JPEG 2000, FLV, MPEG, MPEG-TS, RealMedia, Flash, AAC, AIFF, AMR, AC-3, WavPack, Core Audio, MIDI, xz, bzip2, Zstandard, tar, cabinet, fonts, Windows and Linux programs, Outlook mail stores, JSON), and finds the files inside a tar too. The signatures are in data/filetypes.json now, and every sector is matched against all of them with one look-up
- Find Lost Files reads ext4 (and ext2 and ext3) itself: every file with its name, folder and pieces, the names of deleted files, and after a quick format, the files from the old file records the format left behind
- Find Lost Files gives files their names back after a quick format of a FAT or exFAT drive, from the old folders still on it
- Find Lost Files finds plain text files by what's in them
- tests/bench: a recovery benchmark. Test drives (NTFS, FAT32, exFAT, ext4; files deleted, or quick-formatted) with known files, recovered by DiskAnvil, The Sleuth Kit and PhotoRec and scored the same way, so each change to Find Lost Files is measured
- New Partition Table and Wipe Disk no longer just fail with "Error synchronizing after initial wipe: Timed out waiting for object" on drives that are slow to show a change (eMMC especially, seen on an Acer Cloudbook with DiskAnvil Live). That's UDisks giving up waiting after its first step, before it has written anything: DiskAnvil now lets the system catch up and tries again (longer on eMMC), and a new table that still won't go through UDisks is written directly with sfdisk and checked. A wipe is only called done, and only gets its certificate, when every sector really was written. When something fails, the message now includes what the kernel said about the drive
- Scan for Bad Sectors counts each bad sector as soon as it's found. Before, the count only moved every 64 MB scanned, so a drive stuck in one bad patch (each sector taking it seconds) showed red on the map with "bad sectors so far: 0" for up to an hour
- Mounting a Windows drive that Windows didn't shut down fully (hibernated by Fast Startup, which Windows has on by default, or after a crash or power cut) no longer fails with Linux's "wrong fs type, bad option, bad superblock": it's opened read-only, so its files can be copied off, and the message says why and how to make it writable (shut Windows down while holding Shift). Found by a user on a laptop with DiskAnvil Live
- Get Add-ons (and Themes → Get More) is hidden until there's an online list of add-ons to get them from; the docs pointed at a repository that doesn't exist yet. Install from File and Make an Add-on are unchanged
- Write Speed Over Time no longer calls a drive full of random-looking data (one Burn In has just written over, or an encrypted one) a drive "with partitions with something on them": it says what it is
- A Windows drive that Windows didn't close properly (it crashed, lost power, or was switched off while starting: usual for a Windows that won't start) can now be opened for fixing. Linux only changes an NTFS drive marked that way once the mark is cleared, so the tools that fix a Windows (Windows Won't Start, Windows Drivers and Services, Scan for Viruses and the rest) say why it won't open and offer to clear the mark (ntfs-3g's ntfsfix), then open it. One that Windows left hibernated (Fast Startup) still says to shut Windows down fully first, since clearing that would lose what Windows kept open

## 0.5.2
DiskForge is now called DiskAnvil (too many other things are called DiskForge). Your settings, add-ons, virus list
and the rest move over by themselves the first time it starts, the new package replaces the old one, and DiskForge
Live sticks keep working: Make a DiskAnvil Live USB can update them.

New:
- Who's Using It? (offered when a drive won't unmount because it's busy, and on a mounted partition's right-click menu): the programs with something open on it and what, an attached disk image on it or a drive mounted inside it, with Close It, Stop It and Try Again. Linux and DiskAnvil Live
- Why Did It Crash? (Tools menu, and a tile in DiskAnvil Live): a Windows that keeps blue-screening, freezing or restarting, explained from its own records without starting it. Its event log (read by our own reader), its crash dumps and its error reports give each stop: the stop code in plain words, the driver whose code was running and what it is, a held power button, a power cut or hard freeze, dying on the way to sleep, and the disk or hardware errors logged just before. Then what they have in common, and what to do
- Windows Won't Start (Tools menu, and a tile in DiskAnvil Live): two common reasons fixed from outside Windows. An update it's stuck on ("Undoing changes", "Working on updates" for ever) is undone: its list of things to do at the next start (pending.xml) set aside and the COMPONENTS registry file's pointers to it taken out, the way DISM's /RevertPendingActions does (the Windows version runs DISM itself). Windows' registry files are each checked, and a damaged one put back from an earlier day: from RegBack or from System Restore's shadow copies. Whatever is changed is kept next to itself, renamed
- Are My Files Still OK? (Tools menu, and a tile in DiskAnvil Live): a fingerprint (SHA-256) of every file in a folder, kept in the folder as "DiskAnvil fingerprints.sha256" (sha256sum -c reads it too), and checked again later. Each file is the same, damaged (changed though its date didn't: bit rot or a failing drive), changed by being saved since, missing, unreadable or new, worst first, with a report to save
- Burn In a New Drive (Tools menu, and a tile in DiskAnvil Live): a new, shucked or second-hand drive worked hard once before it's trusted: its own short self-test, every byte written and read back (once, or twice with every bit flipped; a fake drive is caught too), its long self-test, and its health counters compared from before to after (reallocated, pending and uncorrectable sectors fail it; cable errors and heat are a warning). A verdict and a PDF report. It erases the drive, after its name is typed
- Write Speed Over Time (Tools menu, and a tile in DiskAnvil Live): a lot written at once (into a test file in the drive's free space, deleted afterwards, or over a whole empty drive), the speed drawn as it goes, and where it fell: the size of an SSD's or stick's fast cache and its real speed after it. Cheap and fake drives show themselves. Data that can't be compressed, straight to the drive past the cache
- Rescue Copy skips a dying head: a hard drive's data takes turns between its heads in bands, so when one head of several is dying its bands fail again and again at the same spacing. Once that's seen, the bands still to come are jumped over and copied last, so the other heads' data comes off first instead of the drive grinding at every bad band (on by default, under "Go easy on the drive")
- Self-Encrypting Drive (Action menu, and a tile in DiskAnvil Live): asks a drive whether it encrypts in hardware (TCG Opal 1 and 2, Pyrite, Opalite, Ruby, Enterprise), whether its locking is on and whether it's locked now, from its own answer (read-only). A second-hand drive locked with a password nobody has is reset with the PSID printed on its label: it's put back as it left the factory, erased for good, after the PSID and the drive's name are typed. Our own code from TCG's published specifications, through SCSI security commands (SATA, SAS, USB adapters that pass them on) or NVMe's; never the system drive
- Hardware Check (Tools menu, and a tile in DiskAnvil Live): the rest of the PC. What's in it (processor, memory, board, firmware), its battery's wear (what it holds against what it held new, and its charge cycles), its processor worked flat out for 1, 3 or 10 minutes with its temperature drawn (too hot, or slowing itself down, and what to do), every key pressed lighting up, the screen in solid colours for dead pixels, and the camera's picture. A report, as a PDF too
- DiskAnvil Live's boot menu: "Start this PC's own system" (Windows Boot Manager, or the PC's own drive's start-up, as if the stick weren't in, for UEFI and BIOS PCs), "Large text and high contrast" (everything half as big again, high-contrast colours), and "Check the stick, then copy it to memory" under Tools and troubleshooting
- DiskAnvil Live's settings on its stick: "DiskAnvil Live settings.txt" at the top of the stick, editable on any computer, read at every start: the keyboard layout, the time zone, a Wi-Fi network to join, a tool to open once the screen is up, drives write-protected, large text. Each setting is checked; nothing in it is ever run as a command. New sticks get it with every setting switched off
- bcachefs drives are recognised everywhere (our own probe, checked against libblkid, so the Windows version and Recover Partitions name them too) and open on DiskAnvil Live. Where they don't open (bcachefs left Linux's own kernel in 6.17; newer ones need bcachefs-dkms), it says why. On Windows, a Linux file system that can't be opened says DiskAnvil Live can
- Try Starting It keeps the PC responsive: the virtual machine gets memory from what's free (half of it, 1 to 4 GB), more than the PC has free can't be given, and it runs below everything else for the processor and the drives. A drive that only holds files (no system on it to start) is pointed out before it's tried
- Which Files Were Hit? (in Rescue Copy, once it couldn't read everything): reads the copy's FAT, exFAT or NTFS file systems and lists each file with unreadable parts and how much of it is missing, so a map of bad spots becomes "these files are damaged, the rest are fine". The list can be saved next to the copy
- Write-Protected Drive (Action menu, right-click a stick, and a tile in DiskAnvil Live): says why a stick, card or drive won't let anything be saved to it, and fixes what a program can: Linux's read-only flag, DiskAnvil Live's write protection, a file system opened read-only after errors (repaired and opened again), and on Windows the setting that write-protects every USB drive and diskpart's read-only marks. A card's lock switch and a stick that locked itself because it's wearing out are said plainly, with no pretend fix
- DiskAnvil for Windows: the same program on 64-bit Windows 10 and 11, with an installer (Program Files, the Start menu, a desktop shortcut if you want one, and Settings → Apps to remove it) or a zip to run it from a folder. Partitions, formatting, Disk Health, the USB makers, Check a USB Stick, Clone, Back Up and Restore, Disk Usage, Disk Cleanup, Optimize Drives, Recover Partitions, Find Lost Files and Scan for Viruses all work there, and it formats FAT32 over 32 GB, which Windows itself won't. The README's Windows part says what's different
- Scan for Viruses (Tools menu, and a tile in DiskAnvil Live): looks through a drive or a folder with ClamAV, or on Windows with Microsoft Defender when ClamAV isn't installed. On Linux the drive is mounted read-only while it looks. Quick checks programs, scripts and documents; Everything checks every file
- Scan for Viruses also finds files dressed up as something else: `invoice.pdf.exe`, names with a hidden character that flips them around, and programs named like a picture or a document
- On a drive with Windows on it, Scan for Viruses goes through everything that starts with Windows, read straight from its registry files, and shows the odd ones. It can switch them off, after backing up what it changes into a "DiskAnvil backups" folder on that drive
- It checks the boot files too: who signed each one against the PC's own Secure Boot lists, the boot entries, the MBR's boot code and the Secure Boot settings, and can put Windows' own boot files back. On Linux it adds fwupd's firmware checks
- Odd startup programs and boot files can be looked up online by their SHA-256 fingerprint (CIRCL's hashlookup), only when you say so, every time. Nothing else is sent
- Found files are deleted only after you've seen the list, and every deletion is written down in a log. In DiskAnvil Live the virus list is kept on the stick (when it was made with Make a DiskAnvil Live USB), so it only needs a small update next time
- Give New IDs (Action menu): gives a copy of a drive its own disk, partition and file system IDs, so it can be used next to the drive it was copied from, and fixes a Linux on it to match (fstab, crypttab, GRUB, systemd-boot, keeping each old file). When two drives share IDs, a bar at the top says so and offers it
- Find Lost Files brings deleted files back with their names and folders from FAT, exFAT and NTFS drives, and the files in Windows' Recycle Bin under their old names. On NTFS it reads the change journal for names of files whose records were reused, and lists what was deleted recently, newest first. Files found by what's inside them still come after, as before
- Find Lost Files looks in Windows' earlier versions of a drive (shadow copies) and brings back what has changed or gone since, in folders named after the date of each copy. DiskAnvil reads them with its own code, so this works on Linux and DiskAnvil Live too
- Find Lost Files opens virtual machines' disks: .vdi, .vmdk, .vhd, .vhdx and .qcow2
- What This PC Did (Tools menu): what system is on a drive and what it was used for, from its own records, without starting it. Windows: version, name and owner, install and last shutdown, USB drives plugged in with their serials and times, programs run, files and folders opened, searches and what was typed, websites and downloads (Chrome, Edge, Brave, Vivaldi, Opera, Firefox), networks joined, accounts. Linux: distribution and kernels, accounts, sign-ins, start-ups and shut-downs, programs installed and removed, recent files, websites. Mac: version and accounts. Saved as a web page, CSV or PDF
- Where photos and films were taken, by name and without the internet (GeoNames' places), with a link to OpenStreetMap that asks first; Find Lost Files' Where They Were Taken puts them on a world map. Phone films (iPhone and Android) say where too, with the phone's model and the time in its own time zone
- A photo's details add the camera's serial number, which way it faced, the satellites' time (and from it the camera clock's time zone), and signs it was edited after it was taken
- Documents say when they were last printed, how many times they were saved, the time spent editing, the template, manager and category; a PDF saved again lists its earlier versions as files of their own
- Fingerprints (MD5, SHA-1, SHA-256) for found files, a SHA256SUMS file with what's saved, and a report of what was found as a web page, CSV or PDF
- The viewer looks closer: lighter, darker, the dark parts lifted, grain smoothed, sharpened, and blur taken back out (out of focus, or a movement drawn along its streak), saved as a new picture that says what was done. Look Closer (Tools menu, and a Live home tile) opens any picture or film from anywhere in the viewer with all its tools, not only found files. Pick a Spot draws a box around part of a picture, or of a paused film's frame (a face or a number plate on a security camera), shows it on its own to work on, and saves it bigger. More forensic tools, the kinds police video labs use: a JPEG decoded again within what it stores, Wiener de-blurring and a lens's disc, non-local means, uneven-light (homomorphic) and Retinex, single channels and the most-contrast one, a blown-out overlay, video levels to full, one field, a picture's proper shape, a wide lens's bend (fitted to three clicks), stacking by middle value or without outliers, the sharpest frames only, and a number plate followed by its corners frame to frame; pictures shown bigger are smoothed (Pixels shows the squares). Forensic video tools: local contrast (CLAHE), grain smoothed with edges kept, deinterlacing, Straighten (four corners made square-on), Stack Frames (the frames around a spot lined up to a fraction of a pixel and put together, also at twice the size) and a steadied copy of a shaky film; enlarging is Lanczos now. Enhance profiles: ready-made ones (too dark, out of focus, night camera, scanned page...), your own saved under a name, and shared as small files that are dropped on the viewer. Films play from a tenth of normal speed, step a frame at a time, zoom in while playing, are enhanced live, and save a frame or a slowed-down copy
- Files Windows keeps compressed come back whole: Find Lost Files unpacks NTFS compression and compact.exe's (CompactOS, CompactGUI) itself, deleted files too. Where Linux can't read them (DiskAnvil Live, or with ntfs-3g), Windows Drivers and Services, Scan for Viruses, Save My Files and putting Windows' boot files back unpack them straight from the drive, read-only
- Find Lost Files previews PDFs (their first page), Word, Excel, PowerPoint and OpenDocument files (their text), what's in archives, and songs and films (their details and cover, and a frame from a film when ffmpeg is installed). A separate program makes them, in a sandbox on Linux, so a damaged file can't take DiskAnvil down
- Drive settings in Properties for every SATA drive on Linux, SSDs too: power saving, the write cache and read-ahead, plus when to spin down and seek noise for hard drives
- Disk Health: the conveyance self-test for hard drives, Turn SMART On, and the last tests DiskAnvil saw finish
- Secure Erase on NVMe drives, on Linux: Sanitize (block erase or crypto erase, whichever the drive has) and the sector size it should have afterwards
- New Partition at the end of an SSD can leave part of it unused, so it stays fast and lasts longer
- DiskAnvil Live shows a hidden area (HPA) at the end of a SATA drive in Properties, and can give that space back
- BitLocker drives show as BitLocker and unlock with their password or their 48-digit recovery key. On Windows, Change BitLocker Password too
- Help → Support DiskAnvil (Ko-fi), and a line about it in About
- `--open virus-scan`, `remote-help`, `net-boot`, `live-on-pc`

Getting files back:
- What Happened? (Tools): start from what went wrong. It gives honest odds (an SSD with TRIM on erases deleted files within minutes), what not to do, and which tool to use. On a failing drive it makes a Rescue Copy before anything checks it
- Find Lost Files shows when a file was made, changed, last opened and deleted (FAT, exFAT, NTFS), a photo's details (when it was taken, the camera and lens, where), and a PDF's or Office file's own properties
- A viewer for found files before they're saved: pictures to zoom into and page through, PDFs page by page, films and songs that play, a document's words and the bytes of anything else. It's a program of its own, sandboxed on Linux, so a damaged file can't take DiskAnvil down
- Found files open in their own program or drag out to a folder. The copies for that never go on the drive being searched, and they're gone when Find Lost Files closes
- More kinds of files found and shown: camera raw photos, TIFF, PSD, RAR, MKV, FLAC, WMV, gzip, Office 97 files, emails and mailboxes, RTF, web pages, SVG, calendars and contacts
- Found files get names from what's inside them (a photo's date and camera, a document's title, a song's tags), can be sorted by kind and date, show small pictures, have their copies marked and are checked to see if they open
- Inside: each found file's parts, with the damage marked, and a hex editor that works on a copy
- Repair a Copy fixes PNG, JPEG, Office, PDF, gzip, WAV and SQLite files, and films that lost their index (with a working film from the same camera)
- Find text by the words you remember, in deleted files, Windows' page file and Word's AutoRecover files
- The small pictures Windows keeps of photos (thumbcache, Thumbs.db), even of ones that are gone
- Ransomware: its notes and the endings it adds are spotted, its family named, and it says what can be done (a free decryptor, Windows' earlier versions, the deleted originals)
- On a failing drive, Find Lost Files keeps a Rescue Copy of everything it reads, so nothing has to be read twice
- Btrfs files deleted since an older copy of its file tree (needs btrfs-progs)
- A timeline of what the drive kept, by date, saved as CSV or PDF

Drives:
- Disk Health: eMMC wear, whether partitions are aligned, SMR drives, known firmware bugs (Samsung 980 and 990 PRO), and What's That Noise?
- Disk Health compares a Seagate drive's own FARM hours with SMART's, which shows a history that was wiped
- Disk Health shows Backblaze's lifetime failure rate for the drive models in their records (Backblaze Drive Stats)
- Format as an SD Card: the SD Association's layout for the card's size, with our own exFAT and FAT16
- Bad Sectors: Refresh Slow Areas on an SSD (experimental): slow spots are read and written back unchanged
- Sector Size, in DiskAnvil Live: switches an ATA drive between 512 and 4096-byte sectors, when the drive can
- Properties shows a USB drive's speed, port and controller, and says so when a USB 3 drive runs at USB 2 speed
- LUKS: back up the encryption header and put it back (the same bytes cryptsetup writes)
- VeraCrypt volumes unlock, with a PIM, keyfiles, hidden and system volumes
- RAID arrays, NAS drives and Windows dynamic disks open read-only, from a bar that says they're there or from Tools

Fixing a PC:
- Windows Product Key: the one in the PC's firmware and each Windows install's, with generic keys explained
- Windows Drivers and Services: newest first with their makers. A suspect one can be switched off, with a backup
- Save My Files: people's folders and browser bookmarks off a drive, going on past what can't be read
- Boot Menu Entries (Tools): change the order, pick what starts next time, switch entries on and off, add and remove them, and a report of how the PC starts
- Repair Linux Boot, in DiskAnvil Live: GRUB, Fedora's shim and systemd-boot put back by the install's own tools
- Try the Repair First: a stand-in takes a file system repair, so you can look at the result before the drive changes
- Make Room for Windows Recovery (Windows): Microsoft's steps for update error 0x80070643 (KB5028997), done for you

Backups and records:
- Backups use zstd's seekable format, so Find Lost Files can read one without restoring it
- Restore from Clonezilla: partclone images, split and packed ones too, checked by their checksums
- Try Starting It: a drive or a disk image started in a virtual machine (QEMU), read-only, its changes thrown away
- A certificate of erasure (PDF) after a wipe, with Check It to read the drive back; Disk Health's report and benchmark results as PDFs too
- Evidence images: E01 files written and read by our own code (libewf reads them the same), with a case report

DiskAnvil Live:
- Make a DiskAnvil Live USB can keep your changes between starts (settings, downloads, programs) and add a drive for files (exFAT) on the rest of the stick. A stick made that way can be updated without wiping it
- ISO files copied into that drive's ISOs folder start from the boot menu, under Other ISOs on this stick (needs Secure Boot off)
- Put DiskAnvil Live on This PC (File menu): a partition in free space on the PC's own drive, last in its boot menu, so no stick is needed. Update It and Take It Off too. UEFI PCs only
- Start Other PCs from This One: PCs on the same network start DiskAnvil Live from it, with nothing installed on them, Secure Boot on or off
- Let Someone Help: someone you trust on the same network sees the screen (VNC) or gets a terminal (SSH), with passwords made up each time
- Write-Protect Every Drive: every drive but the stick is read-only, drives plugged in later too, from the boot menu or Tools; one can be let through to save to

Changed:
- Disk Usage says why a drive counts more space as used than its files add up to

Fixed:
- Find Lost Files was cut off on small screens. It fits any screen now, and remembers its sizes
- Saving found files closed Find Lost Files, and so did Enter. It stays open now, and marks what's been saved
- Thumbnails scrolled away and back could stay a blank card, and big PDFs only showed as ".pdf"
- Backups with something after their end are called that again, not damaged
- Windows dynamic disks on MBR are found the way Linux shows them, and their volumes open read-only
- On Windows, Make Room for Windows Recovery found no drive, and Windows Product Key and the Windows picker listed the
  running Windows twice
- Typing a drive's name to confirm in Clone, Restore or Rescue Copy could move the keyboard to another button, so a space pressed Cancel
- Check a USB Stick's map stayed yellow after a good check. Now it turns green
- Tall windows could run off a small screen
- Write Image to USB, Make a Windows USB and Make a DiskAnvil Live USB now refuse to write onto the stick the image is on
- The unlock window's explanation stretched the window instead of wrapping
- Change Passphrase is greyed out for BitLocker drives on Linux, where only Windows can change their password

## 0.5.1
New:
- DiskAnvil Live: a rescue stick that starts any PC, new (UEFI, Secure Boot on is fine) or old (BIOS), into a small desktop with DiskAnvil, TestDisk, PhotoRec, a browser and a terminal, plus memtest86+ in the boot menu. It keeps a log of every start on the stick. Built from `rescue/`, see [docs/DISKANVIL-LIVE.md](docs/DISKANVIL-LIVE.md)
- DiskAnvil Live has its own look (logo, boot menu, boot animation, icons, desktop theme) and opens on a home screen with big tiles for the usual jobs
- Make a DiskAnvil Live USB (File menu, or right-click a stick): puts DiskAnvil Live on a stick as normal files on FAT32 and checks every one, so the stick still works for files. Open Logs shows what a used stick saved
- Find Lost Files (Action menu, or File menu for disk images): gets deleted files back, or files off a drive that was formatted or won't open, by what's inside them (pictures, documents, PDFs, videos, music, archives). Thumbnails and a preview, each file says if it looks whole, and you save the ones you tick to another drive. It only reads the drive it looks through
- Check a USB Stick (Action menu, or right-click a stick): finds bad spots and fake sticks that say they're bigger than they are. It says how much a fake one really holds and can make it safe to use. Quick takes minutes, Full checks every byte
- Make a Windows USB (File menu): a Windows 10 or 11 install stick from Microsoft's ISO that starts with Secure Boot on. install.wim gets split with wimlib when it's too big. Windows 11 options: skip the TPM/Secure Boot/RAM check, no Microsoft account, local account, skip the privacy questions, no automatic BitLocker
- Write Image to USB takes compressed images (.xz, .gz, .bz2, .lzma, .zst, or a .zip) and any checksum (MD5, SHA-1, SHA-256, SHA-512, or a SHA256SUMS file)
- Write Image to USB can copy a Linux ISO's files instead, so the stick stays usable for files (UEFI only). Ubuntu and Debian live sticks can keep changes between starts
- Tools > Quick Fixes: the DiskAnvil Live home screen on a normal PC
- A DiskAnvil Live theme (View > Theme)
- `--open <tool>` opens just one tool, for launchers (write-image, windows-usb, rescue-usb, check-stick, lost-files)
- `--log <file>` writes down what DiskAnvil does, for bug reports
- A .deb for Debian and Ubuntu (`packaging/deb/build.sh`)

Changed:
- Secure Erase says in plain words why a drive refused it and what to do instead (most USB adapters block it, Wipe Disk works through any of them), and warns about USB before it starts
- Secure Erase on a frozen drive: Unplug and Replug walks you through pulling the drive's power and plugging it back in, finds the drive again (even under a new name) and checks it's not frozen anymore. On DiskAnvil Live it also asks old controllers to look for the drive, which they don't do by themselves
- New Partition Table only asks for the admin password when something on the drive is in /etc/fstab or encrypted
- On a live system, the system's own image isn't listed as a drive anymore
- On a screen smaller than the window (small laptops, VMs) it opens maximized
- Staging a release also builds DiskAnvil Live, and publishing attaches the ISO

Fixed:
- After a Secure Erase the drive shows up blank right away. Before, it kept showing its old partitions until DiskAnvil was reopened
- A window that needed a drive unmounted first (Back Up, Clone, Rescue Copy...) waited forever when the unmount failed. Now it says the drive couldn't be opened
- Pressing Enter in Write Image to USB, Back Up or Restore no longer opens the file picker

## 0.5.0
Everything new since 0.4.3.

Safety:
- A drive's name can't steer an add-on anymore: a name starting with "-" can't turn into an option, "/" and ".." can't point at another folder, and names with hidden characters are refused
- Add-ons that use admin power (pkexec, sudo) or run a shell ask every time, with a warning. The question shows the command one part per line
- Look-only add-ons (new `look_only` field) run in a read-only sandbox: they can't change files, use the network or reach other programs. Only these are offered on the system disk
- "Don't ask again" is tied to the add-on file, so any change to the file asks again
- Add-ons that turn up in the add-on folder without going through DiskAnvil are flagged until you say they're yours
- The online add-on list is signed with a key that isn't on GitHub, and DiskAnvil checks the signature
- Drive names, file names and backup descriptions are shown as plain text, and hidden characters (like ones that flip text direction) are dropped
- Check for Updates builds the release link itself instead of opening whatever link comes back
- Rescue maps whose blocks don't add up are refused, and Clone refuses partition tables that run past the end of the drive
- Every release now runs crash tests: thousands of damaged add-ons, lists, signatures, backups, maps and partition tables, also in a build with memory checks
- Programs DiskAnvil starts (add-ons, terminals) don't get handed an open drive anymore

New:
- Stop button: wipes, checks and self-tests get a bar at the top showing how far along they are, with a Stop button (also on the toolbar). A drive's own Secure Erase says up front that it can't be stopped
- A warning bar at the top when a drive is failing or needs a look, with Back Up (or Rescue Copy), Details and Dismiss. It comes back if things get worse
- Disk Health explains itself: every reason behind the verdict, what each number means, and the ones that count are in bold. It goes by the numbers Backblaze's drive stats tie to failures. Connection errors say to check the cable, since the drive itself may be fine
- Firmware: Disk Health shows the drive's firmware and asks fwupd if there's a newer one. DiskAnvil never installs firmware itself
- Btrfs: error counts for each Btrfs partition in Disk Health, and a scrub now or every month
- Recover Partitions: put a lost or damaged partition table back, from the copy GPT keeps at the end of the drive, from a layout DiskAnvil saw on that drive before (it keeps the last 10), or by scanning the drive for file systems
- Inspect Partition Table: the MBR, both GPT copies and the partition list as they are on the drive, checksums checked, plus any sector in hex. Only reads, so it works on the system disk too
- Partition type and flags (GPT attributes, the MBR boot flag)
- A lock on encrypted partitions in the map: click it to unlock or lock
- Power settings for hard drives: when to spin down, how hard to save power, the write cache, and Sleep Now
- Rescue Copy can go easy on a failing drive: pause when it's too hot, rest after a run of read errors, or cap the speed
- RAID arrays are listed like drives, with their status (checking, rebuilding, degraded), and you can start a check
- LVM volume groups are listed like drives, their logical volumes as the volumes (needs udisks2-lvm2)
- Add-ons can ask for things in a form, have their own settings, and show their output in a window. Every add-on action is in the Tools menu, with the reason when one doesn't fit, and you can pin actions to the toolbar or give them a shortcut
- Add-on Maker: make or change an add-on in a window instead of writing JSON
- Themes: Classic, Deadshadow and High Contrast built in, theme add-ons, and a Theme Maker. Danger stays red and text stays readable whatever the theme
- Clone Drive: copies a whole drive onto another one, skips empty space, and can grow the last partition into a bigger drive. Pick whether the copy replaces the old drive (same IDs) or sits next to it (new IDs)
- Back Up and Restore: saves a drive or partition to a compressed .img.zst file with a checksum, and checks the whole backup before restoring anything
- Rescue Copy: gets what's still readable off a failing drive, easy parts first. Stop it any time and carry on later; the map file works with GNU ddrescue too
- Scan for Bad Sectors now draws a map of the drive as it goes: green is fine, orange is slow, red can't be read
- Disk Usage: a map of what's using the space on a drive, click into folders
- Disk Cleanup: old package files, packages you've uninstalled, old system logs, your cache folder and the trash
- Optimize Drives: TRIM now, or every week
- Btrfs Snapshots: see your subvolumes and snapper's snapshots
- Secure Erase: the drive's own erase command (ATA and NVMe), with help for drives that are "frozen"
- Get Add-ons: install add-ons from the online list (checked against a checksum before installing)
- Flatpak and AppImage downloads on each release
- Ready for translations (see CONTRIBUTING.md)
- Disk health (SMART): healthy/warning/failing on every disk, temperature, hours, bad sectors, self-tests
- Write an ISO to a USB stick, with an optional SHA-256 check and verification afterwards
- Encrypted drives: encrypt when formatting or creating a partition, unlock, lock, change passphrase
- Wipe a whole disk with zeros
- Check for errors and repair
- Mount at startup (adds an /etc/fstab entry under /mnt)
- Safely remove USB drives
- Open .iso and .img files as disks
- Benchmark read speed, access time and write speed
- Progress bar for long operations
- Fix: actions that ask something first (repair after a check, format, delete, resize...) could fail with "disk not found" if the disk list refreshed while the question was open
- Right-click any partition, free space or drive to get everything you can do with it, partition and drive options together
- Scan for bad sectors and repair them (rewrites just those sectors so the drive swaps in spares)
- Long self-test button in Disk Health
- Add-ons: JSON files that add menu actions (Tools → Add-ons), with three examples in examples/addons

## 0.4.3
- Check for Updates says so when there's no release, instead of "Not Found"
- Includes the 0.4.2 wording changes (0.4.2 was taken down before it was tested)

## 0.4.2
- Simpler wording in the help, About window and docs

## 0.4.1
- Switched the license to GPL-3.0-or-later

## 0.4.0
- Renamed to DiskForge (it was Disk Manager)
- Help (F1), About window, Check for Updates
- App icon, man page, AppStream metadata

## 0.3.0
- Resize partitions (ext4, btrfs, NTFS, FAT32)

## 0.2.0
- Format, create and delete partitions, rename, new partition tables

## 0.1.0
- First version: view disks, mount/unmount
