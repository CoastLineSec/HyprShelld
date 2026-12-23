# Navigate by touchpad

[User guide](../index.md) · [Input](../input.md)

## Swipe between workspaces

1. Open **Input → Gestures → Add gesture**.
2. Pick a finger count your touchpad recognizes, such as three. Choose
   **Horizontal swipe → Navigate workspaces**.
3. Keep the scale at 1 for your first test. Leave **Allow while compositor
   gestures are inhibited** off to respect apps that reserve gestures.
4. Choose **Done**, review the list and select **Save & apply**. This saves
   pending **Global** changes too.
5. Try swiping. Tune distance, speed and cancellation in
   [Workspaces](../workspaces.md). On 0.57.2, **Reverse swipe movement**
   changes the direction of an individual swipe without changing its speed.

## Add a different action

Swipes and pinches accept two to nine fingers and optional modifier keys.
A modifier can give a familiar motion a second purpose.

| Goal | Action |
| --- | --- |
| Zoom as your fingers move | Choose a pinch with **Cursor zoom → Live** |
| Change a window's size | **Resize window** or **Fullscreen state** with Maximize |
| Toggle tiling | **Floating state → Toggle** |
| Move a scrolling window | Use a swipe with **Move scrolling window** |
| Show a special workspace | **Special workspace** with the exact workspace name |
| Close a window | **Close** with a timeout between 10 and 2,000 ms |

Switching actions can change an incompatible direction. Swipe scale ranges
from 0.1 to 10. Pinch scale stays at 1.

## If one gesture wins every time

Check the order. A general swipe can match before a specific direction.
Move the more specific gesture up, or change the fingers or modifier.
Settings checks the whole order before allowing a move. You can have up
to 64 gestures.

A **Compatibility record — read only** keeps a saved gesture the editor
cannot recreate. You can leave it in place, reorder it when valid or remove
it. **Discard draft** reverses unsaved changes. Resetting Global Input
also removes gestures from the draft.
