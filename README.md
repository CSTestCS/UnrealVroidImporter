# VRoid Importer for Unreal Engine 4.27

An editor plugin for Windows that imports `.vrm` models (VRM 0.x and VRM 1.0, e.g. VRoid Studio exports) and makes
them game-ready in one step. Every model keeps **its own skeleton and proportions** and plays the animations made
for one **base VRoid skeleton** by inheriting their bone rotations. Import also sets up material instances,
spring bones and colliders.

The plugin lives in [`Plugins/VRoidImporter`](Plugins/VRoidImporter).

## Installation (Blueprint or C++ projects)

The plugin contains C++ code, so it has to be compiled **once**. After that it can be used in any 4.27 project,
including Blueprint-only ones, without turning them into C++ projects.

1. Install **Visual Studio 2019** with the *Game development with C++* workload (needed once, for the build).
2. Run the build script with your engine folder and the place to install to:

   ```bat
   Plugins\VRoidImporter\Scripts\BuildPlugin.bat "C:\Program Files\Epic Games\UE_4.27" engine
   ```

   * `engine` installs it into `UE_4.27\Engine\Plugins\Marketplace\VRoidImporter`, which makes it available to
     every project. Run the command prompt as administrator if the engine is under *Program Files*.
   * Pass a project folder instead (`... "D:\Projects\MyGame"`) to install it into that project's `Plugins` folder only.
   * Leave the second argument out to only build. The result is written to `Build\VRoidImporter`.
3. Open the project and enable **VRoid Importer** in *Edit → Plugins* (category *Importers*), then restart.

The compiled plugin can be copied to other computers that use the same engine version (4.27). They do not need
Visual Studio to use it in the editor.

> **Packaging:** the importer is editor-only, but the spring bone and retargeting nodes run in the game. UE 4.27
> therefore builds a small game executable when it packages a project that uses this plugin, and that step needs
> Visual Studio on the computer doing the packaging. The project itself stays Blueprint-only.

C++ projects can also copy `Plugins/VRoidImporter` into their `Plugins` folder and build it with the project as usual.

## Workflow

Drag a `.vrm` file into the Content Browser (or use *Import*).

### First import: establishing the base

The first import creates the **VRoid base** in `/Game/VRoid/Base` (the folder can be changed in the settings):

| Asset | Purpose |
|---|---|
| `SKEL_VRoid_Base` | The base VRoid skeleton. Make or retarget your animations and Anim Blueprints for this skeleton. |
| `SK_VRoid_Base` | The base mesh, built from the first model. It is the animation driver of your characters (see below) and the preview mesh for base animations. |
| `Materials/M_VRoid_Toon`, `M_VRoid_Lit`, `M_VRoid_Unlit` | Base parent materials. Edit them freely: every model's instances inherit the changes. |

The base is created only after you confirm the dialog. The base materials are created before the dialog so they
can be offered as parents. The references are stored in *Project Settings → Plugins → VRoid Importer*
(`DefaultEditor.ini`). Clear *Base Skeleton* and *Base Mesh* there to establish a new base on the next import.

After that, the first model is imported the same way as every later one.

### Every import

A dialog opens with a **live 3D preview** of the model:

* **Material slots:** choose the parent material of each slot. Any material in the project works, and
  *Set parent for all slots* changes them all at once. The preview updates immediately, using the real textures
  and VRM values.
* **Groups:** type a name (e.g. `Armor`), click *Add Group*, then assign one or more slots to it. Each group becomes
  a separate skeletal mesh `<Model>_<Group>` containing only those slots; the rest stays in `<Model>`. The *Preview*
  combo isolates a group, with the other parts ghosted, so you can check the split.

On **Import** the plugin creates these assets next to the imported file:

| Asset | |
|---|---|
| `SKEL_<Model>` | The model's own skeleton, with its own bone positions and proportions. |
| `<Model>`, `<Model>_<Group>` | Skeletal meshes on `SKEL_<Model>`, with morph targets (VRM blend shapes). |
| `Textures/T_<Image>_<Model>` | Textures. Normal maps are flipped to the DirectX convention and sRGB is handled. |
| `Materials/MI_<Slot>_<Model>` | Material instances of the chosen parents. |
| `PHYS_<Model>` | Physics asset built from the VRM colliders. |
| `ABP_<Model>_PostProcess` | Assigned as the meshes' *Post Process Anim Blueprint*: `Input Pose → VRoid Retarget From Base → VRoid Spring Bones → Output Pose`. |
| `BP_<Model>` | A ready-to-play **VRoid Character** Blueprint: the base animation driver, this model and its split parts. Drag it into the level, or set it as the Default Pawn Class. |

### Playing it immediately

1. Once per project: set **Base Anim Blueprint** in *Project Settings → Plugins → VRoid Importer* to your Anim
   Blueprint made for `SKEL_VRoid_Base` (e.g. a locomotion Blueprint). Every `BP_<Model>` created afterwards plays
   it. For characters imported earlier, set *Mesh → Anim Class* in their Blueprint.
2. Import a `.vrm`, then drag `BP_<Model>` into the level or use it as the Default Pawn Class of your Game Mode.
   It is animated, textured and has working spring bones and collision. Add your input handling to it, or reparent
   your own character Blueprints to `VRoid Character`.

## Sharing the base's animations

The animation is evaluated on the **base** skeleton. Each model then copies only the resulting **bone rotations**.

For every humanoid bone, the node takes the base bone's rotation relative to the base's rest pose, in component
space, and applies the same relative rotation to the model's own rest pose. Bones are matched through the VRM
humanoid map, so names and intermediate bones may differ between models.

**Bone offsets and scales are never taken from the base.** Each model keeps its own bone lengths, so a tall,
short, chibi or long-legged model is neither stretched nor squashed toward the base's shape. If the base raises
its arm 40° and bends the elbow 90°, the model does exactly that with its own arm. Nothing has to "fit" between
skeletons.

Two exceptions keep characters planted and moving correctly:

* **Hips:** the base's hip movement (walk bob, crouch, jump) is applied scaled by *model hip height / base hip
  height*, so a smaller model crouches proportionally instead of sinking into the floor. This can be turned off on
  the node (*Apply Hips Motion*).
* **Root:** follows the base root's rotation only.

Non-humanoid bones (hair, skirts, accessories) are left to the model's own spring bones. *Retarget Matching
Non-Humanoid Bones* on the node also copies the rotations of bones whose names exist in the base.

### How `BP_<Model>` is set up

`BP_<Model>` is a Blueprint of `VRoid Character` (a `Character` subclass provided by the plugin):

* **Mesh**, the inherited character mesh: `SK_VRoid_Base` playing the Base Anim Blueprint. It is hidden but keeps
  animating, because it is the animation driver.
* **VRoidModel**, attached to Mesh: the imported model. Its post-process Anim Blueprint finds the base on the same
  actor and inherits its rotations.
* **VRoid_<Group>**, attached to VRoidModel: the split parts. They follow the model through master pose.
* The capsule and mesh offset are fitted to the model's height.

Montages, state machines, IK and root motion all run on the base Anim Blueprint as usual, for example by calling
*Play Anim Montage* on the character. *Hide Base Mesh* can be unticked to show the base next to the model for
comparison.

To build the same setup by hand in any actor:

1. Use a Skeletal Mesh Component with `SK_VRoid_Base` and your base Anim Blueprint as the driver.
2. Add a child Skeletal Mesh Component with the imported `<Model>` and leave its Anim Class empty.
3. Call **Setup VRoid Model On Base** (Model = the child, Base Component = the driver, Hide Base = true).
4. For split parts, call **Attach VRoid Parts To Body**.

To play a base animation on a model without a base component, for example in a level or a cutscene, call
**Set VRoid Base Animation** on the model component. You can also set *Base Animation* on the *VRoid Retarget From
Base* node, which is useful for previewing in the Anim Blueprint editor.

## Spring bones

VRM 0.x `secondaryAnimation` bone groups and VRM 1.0 `VRMC_springBone` springs are stored on the mesh
(`UVRoidModelData` asset user data) with their exact settings: stiffness, gravity power and direction, drag, hit
radius and center.

The runtime reproduces UniVRM's algorithm in centimetres and Unreal axes:

* verlet integration;
* the length constraint;
* sphere and capsule collision;
* a virtual 7 cm tail for leaf bones;
* center space.

Split meshes keep only the chains that move their own vertices. The *VRoid Spring Bones* node exposes wind
(*External Force*), a delta-time clamp and a teleport reset. It runs after the retarget, so hair and clothes react
to the inherited motion.

## Colliders

Every VRM collider (spheres, plus capsules in VRM 1.0) becomes a kinematic body on the same bone in
`PHYS_<Model>`, with identical offsets and radii. The spring bone simulation uses the same colliders.

## Blueprint functions (category **VRoid**)

| Function | |
|---|---|
| `Refresh VRoid Setup` (on VRoid Character) | Re-applies the base / model / parts setup after you change meshes at runtime. |
| `Setup VRoid Model On Base` | Attaches a model to a base component, keeps the base ticking while hidden, and optionally hides it. |
| `Set VRoid Base Animation` | Plays a base-skeleton animation directly on a model. |
| `Attach VRoid Parts To Body` | Makes split meshes follow the body through master pose. |
| `Set VRoid Expression`, `Reset VRoid Expressions`, `Get VRoid Expression Names` | VRM expressions / blend shape groups (`"Joy"`, `"happy"`, `"A"`, `"Blink"`, …). |
| `Get VRoid Model Data` | Humanoid map, spring chains, colliders and expressions of a mesh. |

## Custom parent materials

Any material can be a parent. Instances receive these parameters; a parent can ignore the ones it doesn't use.

| Type | Names |
|---|---|
| Texture | `BaseColorTexture`, `ShadeTexture`, `NormalTexture` (normal sampler), `EmissiveTexture` |
| Vector | `BaseColor`, `ShadeColor`, `EmissiveColor` |
| Scalar | `NormalStrength`, `AlphaCutoff` |

Blend mode (masked or translucent), opacity-mask clip value and two-sidedness are set through instance property
overrides to match the VRM material. A parent should therefore connect *Opacity* / *Opacity Mask* to the alpha of
`BaseColorTexture` × `BaseColor.a`, as the base materials do. Opaque VRM materials keep the parent's blend mode.

## Settings (*Project Settings → Plugins → VRoid Importer*)

* base folder, plus the base skeleton, base mesh, **Base Anim Blueprint** and base material references;
* a default parent override;
* VRoid humanoid bone renaming;
* morph targets;
* physics asset creation;
* post-process Anim Blueprint and character Blueprint creation;
* dialog on/off (automated imports never show it);
* texture and material sub-folders.

## Limitations

* Rotations are inherited relative to each skeleton's rest pose. VRoid and VRM models are all exported in T-pose,
  so they match. A model with a very different rest pose (e.g. an A-pose rig) holds that difference.
* Animations play on the base's proportions, so contacts such as hands touching or feet sliding can differ slightly
  on very different proportions. Correct them with IK in the model's post-process Anim Blueprint if needed.
* MToon is approximated, with no outline, rim or matcap. Swap the base materials for your own toon shader if needed.
* Only the first UV channel is imported, and no LODs are generated.
