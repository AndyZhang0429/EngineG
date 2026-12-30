# Scripts panel

> Language: English (United States) · [简体中文](../../../../zh-CN/help/use/scripting/scripts-panel.md)
> Updated: 2026-12-25
> Manual: [Editor User Manual](../editor-manual.md)

The Scripts panel manages behavior source files.

## Creating a script

Enter a **Class name**, choose **3D** or **2D**, and press **Create**. The editor
creates two files:

- `Scripts/<Name>.hpp`
- `Scripts/<Name>.cpp`

The header derives from `MonoBehavior` for 3D scripts or `MonoBehavior2D` for 2D
scripts and includes an `onUpdate(double deltaSeconds)` stub. Class names must be
valid C++ identifiers, must not be reserved, and must be unique among scripts and
object classes.

The list below shows each script's world and status. A script with a missing
`.cpp` is marked accordingly. The **Delete** button removes the script and asks
for confirmation; if the script is attached, its references are removed too.
Script deletion cannot be undone.

## Attaching scripts

Attach a compatible script to the selected object from either:

- **Attach to Selected** in the Scripts panel, or
- **Attach Script...** in the Inspector's Behaviors section.

The same script can be attached to multiple objects; both entry points can
attach an already used script. Each object owns an independent behavior
instance. The Scripts panel also shows how many objects use each script.

## Example — Create and run the Bob script

This example creates a 3D behavior that moves its owner up and down. It assumes
the quick start project with a 3D mesh; if you skipped the mesh, attach the
script to any 3D object. The motion is visible only in the generated runtime
started by **Start**, not in the stopped Game preview or the Scene view.

1. Focus the Scripts panel (`Ctrl+5`).
2. Enter `Bob` as the **Class name**, choose **3D**, and click **Create**. The
   editor creates `Scripts/Bob.hpp` and `Scripts/Bob.cpp`.
3. Open `Scripts/Bob.hpp` in your text editor and add the `private` member shown
   below. The complete file should be:

   ```cpp
   #pragma once

   #include <engine/objects/MonoBehavior.hpp>

   class Bob : public MonoBehavior {
   public:
       void onUpdate(double deltaSeconds) override;

   private:
       double elapsed_ = 0.0;
   };
   ```

4. Replace the contents of `Scripts/Bob.cpp` with:

   ```cpp
   #include "Bob.hpp"

   #include <engine/objects/BasicObject.hpp>

   #include <cmath>

   void Bob::onUpdate(double deltaSeconds){
       auto* transform = dynamic_cast<TransformProp*>(owner());
       if(transform == nullptr){
           return;
       }

       elapsed_ += deltaSeconds;
       transform->transform.translate.y +=
           std::sin(elapsed_ * 2.0) * deltaSeconds;
   }
   ```

5. Select `Ninja` in Objects. In the Inspector's **Behaviors** section, click
   **Attach Script...** and choose `Bob`. Alternatively, use the Bob row in the
   Scripts panel and click **Attach to Selected**.
6. Save and press **Start**. The mesh should oscillate between its starting
   height and about one unit higher; click **Stop** to end the run.

The header includes `MonoBehavior`; the source includes `BasicObject.hpp` to
make `TransformProp` available. `owner()` returns the object that owns the
behavior, and `TransformProp::transform.translate` is its 3D position. The
`elapsed_` member is needed to accumulate time across frames.

If the mesh is off-screen, use the [Scene view](../rendering/scene-view.md) to frame it or adjust
the camera. If the script cannot be attached, confirm that it is a 3D script and
that `Scripts/Bob.cpp` exists.

For more complete scripting guidance, see the [Scripting Guide](scripting.md),
which covers the `MonoBehavior` lifecycle and property access. For mounting
runtime prefabs through `dynamic_children`, see
[Prefabs and dynamic_children](prefab.md); for mouse and keyboard input, see
[Mouse and keyboard input](input.md).
