# ui_demo

UI toolkit demo (#207), zero assets. Move with WASD / left stick; **Esc** or **Start** opens the pause menu.
Menus work with the mouse, the arrow keys + Enter, or the D-pad + A (B / Esc goes back).

- **Pause**: Resume, Settings, Inventory, Quit (confirmation modal).
- **Settings**: master / music / effects volume (applied to `AudioModule` buses), player name (text field), and
  key rebinding for Jump / Attack / Menu in a scroll list (press a button, then the new key; Esc cancels).
- **Inventory**: 5 x 4 grid; drag items with the mouse, or press A on an item and A again on another slot. Tooltips
  and rich-text descriptions for the hovered or focused item.
- **HUD**: health bar above the player (`worldToScreen` + `healthBar`) and floating damage numbers (`DamageNumbers`).

- **Touch** (#536): on a screen with fingers, or with `MGE_MOUSE_TOUCH=1` and the mouse, a stick for the left thumb, a Dash
  button and II for the menu. Tap (the number tells how many), swipe to dash, hold to pause, pinch and turn the player with two fingers
  (with the mouse: Ctrl).

- **Accessibility** (#535), in the settings: the size of the text, high contrast, colours for the colour-blind, and subtitles with
  a conversation to try them.

`UI_DEMO_SCREEN=pause|settings|accessibility|inventory|capture|quit|touch` starts on a screen (the smoke tests use it).
