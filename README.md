# LeafVerse 3DS Patcher

Makes the **Miiverse** app on your 3DS open [LeafVerse](https://leafverse.streetisreal.com), a Miiverse revival. It can also put Pretendo's Juxt back.

Version 2.0 is a new app written from scratch for LeafVerse. (Version 1.x was based on the Roséverse 3DS Patcher by Project Rosé; its source is kept in this repo for those older builds.)

## What you need
- A 3DS, 2DS or New 3DS with **Luma3DS**.
- **Nimbus** set to **Pretendo**, with your Pretendo Network ID signed in.
- In the Luma3DS menu (hold SELECT while turning on): **Enable game patching** and **Enable loading external FIRMs and modules**.

## Install
1. **HOME Menu:** install `LeafVerse3DSPatcher.cia` with FBI. **Homebrew Launcher:** put `LeafVerse3DSPatcher.3dsx` in `sd:/3ds/`.
2. Open **LeafVerse Patcher** and press **A** to install. Press **X** to put Juxt back instead.
3. Restart, open **Miiverse**, sign in to LeafVerse and tap **Link this console**.

Never delete `sd:/leaf/`: it holds this 3DS's LeafVerse key.

## What it does
- Downloads the LeafVerse patch files over a verified HTTPS connection and saves them to `sd:/luma/`.
- Creates a random sign-in key for this 3DS in `sd:/leaf/` (or keeps the existing one) and writes the sign-in file Miiverse sends to LeafVerse.
- Only your Pretendo ID, country and this key are used. Your console serial, birthday and gender are not sent.

## Building
Every push builds the `.3dsx` and `.cia` on GitHub (Actions tab, latest run, Artifacts).
To build yourself, install [devkitPro](https://devkitpro.org/wiki/Getting_Started) with 3DS support and `3ds-curl`, then run `make`.

## License
MIT. See `LICENSE`. Uses libctru, libcurl, mbedTLS and zlib.

## Credits

- The 3DS patch files this app installs are LeafVerse's own patches, based on **Pretendo Network's Nimbus** patches and the Miiverse patches by **Stary** and **Sono**. Their source is published separately (LeafVerse 3DS Patches, GPL-3.0).
- Miiverse is a trademark of Nintendo. LeafVerse is not affiliated with Nintendo.
