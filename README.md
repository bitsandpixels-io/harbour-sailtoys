<p align="center">
  <img src="icons/172x172/harbour-sailtoys.png" alt="SailToys logo" width="128" height="128">
</p>

<h1 align="center">SailToys</h1>

**SailToys** is a home for small, useful[^1] background tools ("toys") for Sailfish OS.

[^1]: Definitely useful. Probably. Maybe.

Instead of filling your app launcher with separate icons for every little helper,
SailToys keeps all of your toys in one place. Each toy stays quiet in the background,
respects your battery, and fits right into Sailfish OS.

---

## What SailToys does

- **One place for your helpers**: View, start, stop, and configure all installed toys from a single app.
- **Built for battery life**: Toys only wake up when something happens and go right back to sleep when idle.
- **Clean home screen**: Toys live inside SailToys rather than adding extra icons to your launcher.

### Included toy: SnapShare

**SnapShare** is a floating photo tray that makes sharing pictures faster across apps:

- Watches folders you choose — such as Camera, Screenshots, Downloads,
  or any other folder in your home directory — and catches new images as soon as they appear.
- Works with the Sailfish Share menu, so you can send pictures to SnapShare
  from other apps and hold onto them while you switch to where you want to send them.
- Keeps your files untouched: SnapShare never deletes or duplicates your photos.

---

## How to use it

### Managing toys in SailToys

1. Open **SailToys** from your app launcher to see your installed toys as tiles.
2. **Tap a tile** to open that toy's screen and adjust how it works.
3. Use the **quick buttons** at the bottom of a tile to start, stop, or restart a toy right away.
4. Pull down the top menu to **Refresh**, **Search**, or open **Configuration** — where you can check status and choose whether a toy starts automatically when you log in.

### Using SnapShare

1. Tap **SnapShare** in SailToys and start it. Turn on **Start automatically on login** if you want it
   ready whenever your phone boots.
2. Pick how you want to be alerted: a **Floating Overlay**, a **System Notification**, or **Both**.
3. Pull down the menu and open **Configure** to toggle quick folders (Camera, Screenshots, Downloads)
   or pick any accessible folder in your home directory.
4. When a photo is captured or shared to SnapShare, a small stacked photo button floats on screen:
   - **Drag** the button anywhere you like.
   - **Tap** the button to open the image carousel.
   - **Press and hold** an image in the carousel to open the Share menu.
   - Tap **Dismiss** on an image to remove it from the tray.
   - While the carousel is open, **press and hold** the main button to clear all images from the tray.

Removing images from SnapShare only clears the tray — your original files stay safely on your phone.

---

## Building your own toy

Want to add a new toy to SailToys? The repository is organized so you can follow a working example from start to finish:

- **Example toy** ([`toys/`](toys/)): Look at SnapShare inside the `toys` folder to see how a toy is put together —
  a lightweight background worker, its screens inside SailToys, its icons, and its tests.
- **Design & quality guidelines** ([`AGENTS.md`](AGENTS.md)): Start here before building anything new.
  It covers the project's rules for low-power background behavior, how toys fit into the SailToys app, keeping user data safe, and writing text that translates cleanly into other languages.
- **Packaging & testing** ([`rpm/`](rpm/) and [`scripts/`](scripts/)): Everything is bundled into a single
  package per device architecture, with helper scripts for building with the Sailfish OS SDK
  and running automated checks on the emulator.

---

## License

SailToys is open source under the [MIT License](LICENSE).
