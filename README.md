# Trackball

Makes the MacBook trackpad behave like a trackball in every app: flick and lift, and the pointer keeps rolling, slows down and stops. Touch the trackpad to stop it at once. The trackpad and speakers click as the ball turns.

## Install

Needs a MacBook with Apple silicon and macOS 13 or later. Tested on macOS 27 only.

1. Download `Trackball.pkg` from the [latest release](https://github.com/Refoofle/MacBall/releases/latest) and open it.
2. The package is not signed with a paid Apple developer certificate, so macOS blocks it at first. Go to System Settings > Privacy & Security, choose **Open Anyway**, then follow the Installer. It puts Trackball in the `Applications` folder inside your home folder and opens it.
3. Allow Trackball under Accessibility, which apps need to move the pointer. The settings window has a button for it. You have to allow it again after each update.

### Build it yourself

Double-click **Build Installer.command**. It needs Apple's command line tools, builds `Trackball.pkg` and opens it.

To try a change without an installer, run `bash "Build Installer.command" --app`. It makes `build/Trackball.app`. Quit the installed Trackball before opening it.

## Turn it off

Press **⌃⌥⌘T** (Control Option Command T). Press it again to turn it back on.

The menu bar circle shows the state: ◉ on, ◌ waiting, ○ off.

## Settings

Choose **Settings…** from the menu bar circle, or open the app again. Changes apply immediately and are remembered.

- **Ball:** ball type, flick speed, roll length, flick sensitivity and edge bounce. A bowling ball is heavy and rolls steadily, a ping pong ball starts fast and stops soon, and an ice puck glides far. **Edge bounce** makes the ball bounce off the edge of the screen; when off, it slides along the edge. It always rolls on to a display next to it.
- **Clicks:** haptic strength, volume, pitch, how far the ball turns between clicks, and **Catch click**, an extra tap when the ball stops on a button. Slide strength or volume to zero to switch it off.
- **Buttons:** all of these only work in apps that tell macOS where their buttons are.
  - **Button magnet** (off by default) changes the friction a little so a roll that would stop close to a button or link stops on it instead. A higher setting reaches further, up to 90 points.
  - **Next button** (off by default) makes a small flick go to the next button in that direction, up to 240 points away. A higher setting counts stronger flicks as small.
  - **Target glow** lights up the button the ball is heading for.
  - **Learn favorites** (off by default) makes the magnet slowly favor the buttons you click most, from the third click on. **Forget Learned Buttons** erases what it learned.

Flick speed changes only the roll. While your finger is on the trackpad, the pointer follows the tracking speed in System Settings.

### Settings for one app

Choose an app under **Settings for**, or **Settings for [app]…** from the menu bar circle. What you change there counts only while that app is in front. Dimmed settings still follow All Apps. Untick **Use Trackball in this app** to leave an app alone, such as a game or a drawing app.

### What it reads

To find buttons, Trackball reads their position and type, never their text. Learn favorites also reads the internal name a developer gave a button. It stores only a scrambled number for each button and a score, on this Mac.

## Why it cannot hold your mouse

- It only adds movement while no finger is on the trackpad. It never blocks, captures or changes trackpad or mouse input, never hides the pointer and never clicks.
- The shortcut lives in a separate process that force-quits the part that moves the pointer, even when that part is frozen.
- That process also shuts the mover down if it goes silent for 1 second or rolls for 6 seconds non-stop. It stays off until you turn it on.
- If the shortcut is taken by another app, Trackball refuses to start.
- If the menu bar process dies or hangs, rolling stops within about a second.
- Haptics, sound, the glow and the button search run separately, so if one of them hangs you lose that feature, not the pointer.
- A roll ends on a touch, a click or movement from another mouse, and after 4 seconds at most.
- It does not start at login, so a restart always gives you a plain trackpad.

## What does not roll

Two-finger scrolling, drags, clicks and slow pointing. Resting a thumb on the trackpad counts as a second finger. Only the built-in trackpad is used.

Touch sensing and haptics use a private Apple framework, so a macOS update can break them. If the data looks wrong, Trackball stops rolling and says so in its menu.

## Remove

Quit it from the menu, then delete `~/Applications/Trackball.app` and its entry in the Accessibility list.

## Files

- `src/ball.c`: the physics and click timing.
- `src/guard.c`: starts, watches and kills the mover.
- `src/mover.m`: reads the trackpad and moves the pointer.
- `src/buttons.m`: finds buttons near where a roll will stop, from while the finger still moves.
- `src/learn.c`: remembers which buttons are clicked often.
- `src/glow.m`: the light around the target button.
- `src/effects.m`, `src/click.c`: haptics and sound.
- `src/settings.c`: ranges and defaults of every setting.
- `src/main.m`, `src/window.m`: menu bar, shortcut and settings window.
- `packaging/`: icon, app details and installer scripts.
- `test/`: developer tests, run with `bash test/run.sh`. Not used when installing.
