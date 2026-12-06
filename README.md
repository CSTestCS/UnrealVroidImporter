# VRoid Importer for Unreal Engine 4.27

An editor plugin that imports `.vrm` models (VRM 0.x and VRM 1.0, e.g. VRoid Studio exports) and makes them
game-ready in one step: shared skeleton, animations, material instances, spring bones and colliders.

The plugin lives in [`Plugins/VRoidImporter`](Plugins/VRoidImporter).

## Installation

1. Copy `Plugins/VRoidImporter` into your project's `Plugins/` folder (create it if needed).
2. The project must be a C++ project (add any C++ class once if it is Blueprint-only), then right-click the
   `.uproject` → *Generate Visual Studio project files* and build the *Development Editor | Win64* target,
   or simply open the project and accept the rebuild prompt.
3. Enable **VRoid Importer** in *Edit → Plugins* if it is not enabled automatically.

## Workflow

Drag a `.vrm` file into the Content Browser (or *Import*).

### First import – establishing the base

The very first import creates the **VRoid base** in `/Game/VRoid/Base` (configurable):

| Asset | Purpose |
|---|---|
| `SKEL_VRoid_Base` | The base VRoid skeleton every model is attached to. Humanoid bones use the standard VRoid names (`J_Bip_C_Hips`, `J_Bip_L_UpperArm`, …). |
| `Materials/M_VRoid_Toon`, `M_VRoid_Lit`, `M_VRoid_Unlit` | Base parent materials. Edit them freely – every model's instances inherit the changes. |
| `ABP_VRoid_PostProcess` | Post-process Anim Blueprint (`Input Pose → VRoid Post Process → Output Pose`) running spring bones and rotation-only retargeting. |

The references are stored in *Project Settings → Plugins → VRoid Importer* (`DefaultEditor.ini`). Clear
*Base Skeleton* there to establish a new base on the next import.

After the base exists the first model continues with exactly the same steps as every later import.

### Every import

A dialog opens with a **live 3D preview** of the model:

* **Material slots** – choose the parent material of each slot (any material in the project; *Set parent for all
  slots* changes all at once). The preview updates immediately using the real textures and VRM values.
* **Groups** – type a name (e.g. `Armor`), *Add Group*, then assign one or more slots to it. Each group becomes a
  separate skeletal mesh `<Model>_<Group>` containing only those slots; the rest stays in `<Model>`.
  The *Preview* combo isolates a group (other parts are ghosted) so you can check the split.

On **Import** the plugin creates, next to the imported file:

* `<Model>` (and `<Model>_<Group>` meshes) on the base skeleton, with morph targets (VRM blend shapes)
* `Textures/T_<Image>_<Model>` – textures (normal maps flipped to DirectX convention, sRGB handled)
* `Materials/MI_<Slot>_<Model>` – material instances of the chosen parents
* `PHYS_<Model>` – physics asset built from the VRM colliders

Each mesh gets `ABP_VRoid_PostProcess` as its *Post Process Anim Blueprint*, so spring bones work everywhere
(level, Persona, any Character) with no setup.

## How the requirements are met

### Child skeletons / shared animations
UE4.27 has no "compatible skeleton" feature, so every model is merged into the single base `USkeleton`
(model-specific bones like hair or skirts are added to it). Every animation made for the base skeleton therefore
plays on every imported model. Humanoid bones are renamed to the VRoid standard names using the VRM humanoid
map, so non-VRoid VRMs share the base bones too; missing intermediate bones (e.g. no `UpperChest`) are inserted
and extra ones (e.g. `Armature`) skipped to keep the hierarchy compatible.

### Animations only affect rotations
* The base skeleton's translation retargeting is set to **Skeleton** for every bone (bone lengths come from the
  playing mesh), **AnimationScaled** for the hips (so walking/crouching works at any height) and **Animation** for
  the root (root motion).
* The VRoid Post Process node additionally forces every bone's translation and scale back to the playing mesh's
  reference pose (root and hips translation optional), so location and scale always belong to the child model.

### Spring bones
VRM 0.x `secondaryAnimation` bone groups and VRM 1.0 `VRMC_springBone` springs are stored on the mesh
(`UVRoidModelData` asset user data) with their exact stiffness, gravity power/direction, drag, hit radius and
center. The runtime reproduces UniVRM's algorithm (verlet integration, length constraint, sphere and capsule
collision, virtual 7 cm tail for leaf bones, center space), converted to centimetres and Unreal axes.
Split meshes only keep the chains that move their own vertices. Node pins expose wind (`ExternalForce`),
delta-time clamp and teleport reset.

### Colliders
Every VRM collider (sphere, and capsule for VRM 1.0) is converted to a kinematic body on the same bone in
`PHYS_<Model>`, with identical offsets and radii, and also used by the spring bone simulation.

### Expressions (bonus)
VRM blend shape groups / expressions are kept. Blueprint functions (category **VRoid**):
`Set VRoid Expression` (`"Joy"`, `"happy"`, `"A"`, `"Blink"`, …), `Reset VRoid Expressions`,
`Get VRoid Expression Names`, `Get VRoid Model Data`, and `Attach VRoid Parts To Body` (makes split meshes follow
the body through master pose).

## Using a model in gameplay

1. Create a Character Blueprint, set its Mesh to the imported `<Model>` and rotate the mesh **-90° yaw**
   (models face +Y like the UE4 mannequin), Z offset ≈ -90.
2. Assign any Anim Blueprint made for `SKEL_VRoid_Base`.
3. For split parts add more Skeletal Mesh Components and call `Attach VRoid Parts To Body`.

## Custom parent materials

Any material can be a parent. Instances receive these parameters (unused ones are ignored):

| Type | Names |
|---|---|
| Texture | `BaseColorTexture`, `ShadeTexture`, `NormalTexture` (normal sampler), `EmissiveTexture` |
| Vector | `BaseColor`, `ShadeColor`, `EmissiveColor` |
| Scalar | `NormalStrength`, `AlphaCutoff` |

Blend mode (masked/translucent), opacity-mask clip value and two-sidedness are set through instance property
overrides according to the VRM material, so a parent should connect *Opacity* / *Opacity Mask* (alpha of
`BaseColorTexture` × `BaseColor.a`) like the base materials do. Opaque VRM materials keep the parent's blend mode.

## Settings (*Project Settings → Plugins → VRoid Importer*)

Base folder and base asset references, default parent override, humanoid renaming, morph targets, physics asset
creation, post-process Anim Blueprint assignment, dialog on/off (automated imports never show it), texture and
material sub-folders.

## Limitations

* Reimporting over an existing model rebuilds the assets in place; bones that were added to the base skeleton by
  older imports stay in it (UE4 skeletons only grow).
* Choosing *Cancel* in the dialog of the very first import still leaves the base assets in place (they are
  created before the dialog so they can be chosen as parents).
* MToon is approximated (no outline / rim / matcap); swap the base materials for your own toon shader if needed.
* Only the first UV channel is imported; LODs are not generated.
