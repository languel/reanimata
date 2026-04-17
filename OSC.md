# OSC Reference

This document describes the OSC surface implemented in the current Reanimata
source tree. It is meant to be the up-to-date replacement for older Max/MSP
and Pure Data tutorial material.

## Network setup

- Reanimata listens for incoming OSC on UDP port `7110`.
- Reanimata sends outgoing OSC to `localhost:7111`.
- The outgoing host and both ports are compile-time constants in the current
  version, not user-configurable from the UI.

Current source defaults:

- receive: `0.0.0.0:7110`
- send: `localhost:7111`

## Naming and matching

Incoming OSC control is name-based.

- Bones, joints, and layers are addressed by their name.
- Unnamed objects are ignored by incoming OSC matching.
- Reanimata first tries exact name matches.
- If no exact match is found, Reanimata falls back to glob-style pattern
  matching.
- If multiple objects share the same exact name, all of them will respond.

Supported pattern syntax in the fallback matcher:

- `*` matches zero or more characters
- `?` matches a single character
- `[abc]` matches any character in the set
- `[a-z]` matches a range
- `[!abc]` matches any character not in the set
- `{foo,bar}` matches one of several literal alternatives

This is not full regular-expression matching even though some comments in the
source call it "regex".

## Incoming messages

### `/anibone`

Format:

```text
/anibone <boneNameOrPattern> <t>
```

Arguments:

- `boneNameOrPattern`: OSC string
- `t`: float, clamped to `0.0..1.0`

Behavior:

- Drives a bone's animated length multiplier between its configured minimum and
  maximum values.

Example:

```text
/anibone arm_upper 0.35
```

### `/joint`

Format:

```text
/joint <jointNameOrPattern> <x> <y>
```

Arguments:

- `jointNameOrPattern`: OSC string
- `x`: int or float
- `y`: int or float

Behavior:

- Sets absolute joint position.
- This works whether or not the joint's `OSC` checkbox is enabled.

Example:

```text
/joint hand_l 320 180
```

### `/layervis`

Format:

```text
/layervis <layerNameOrPattern> <visible>
```

Arguments:

- `layerNameOrPattern`: OSC string
- `visible`: OSC bool or int (`0` / `1`)

Behavior:

- Sets layer visibility.

Example:

```text
/layervis crowd_* 0
```

### `/layeralpha`

Format:

```text
/layeralpha <layerNameOrPattern> <alpha>
```

Arguments:

- `layerNameOrPattern`: OSC string
- `alpha`: float

Behavior:

- Sets layer alpha.

Example:

```text
/layeralpha fog 0.25
```

### `/layerpos`

Format:

```text
/layerpos <layerNameOrPattern> <x> <y> [z]
```

Arguments:

- `layerNameOrPattern`: OSC string
- `x`: int or float
- `y`: int or float
- `z`: optional int or float

Behavior:

- Sets absolute layer position.
- If `z` is provided, it also sets layer depth.

Current implementation note:

- In the wildcard fallback path, `x` and `y` are applied, but optional `z` is
  only applied on exact-name matches.

Examples:

```text
/layerpos bg 0 0
/layerpos character_arm 120 240 4
```

### `/layerdeltapos`

Format:

```text
/layerdeltapos <layerNameOrPattern> <dx> <dy>
```

Arguments:

- `layerNameOrPattern`: OSC string
- `dx`: int or float
- `dy`: int or float

Behavior:

- Moves a layer relative to its current position.

Example:

```text
/layerdeltapos crowd_* 5 -3
```

## Outgoing messages

Reanimata can also publish joint positions.

Format:

```text
/joint <jointName> <x> <y>
```

Behavior:

- Sent approximately 25 times per second.
- Sent only for joints with the `OSC` checkbox enabled in the joint
  preferences panel.
- Uses the fixed destination `localhost:7111`.
- Sends current joint `x` and `y` only.

Notes:

- The outgoing address is also `/joint`, so a bridge patch can loop data back
  into Reanimata if needed.
- If an enabled joint has no name, Reanimata will still send the message, but the
  name string will be empty.

## Enabling outgoing joint OSC

To make Reanimata send a joint:

1. Select the joint.
2. Open the joint preferences in the `Skeleton` tab.
3. Enable the `OSC` checkbox.

If the joint does not have a name yet, Reanimata assigns a short unique default
name such as `j01` so OSC clients have a stable address to use. You can rename
it afterward.

New layers also receive compact default names such as `l00`, `l01`, and `l02`.

This flag is saved in scene files as the joint's `osc` attribute.

The `OSC` checkbox affects outgoing joint publishing only. It is not required
for incoming `/joint` control.

## Practical tips

- Name your layers, bones, and joints before building OSC control patches.
- Use exact names when possible; the fallback pattern matcher is useful, but it
  is less predictable than explicit naming.
- If you need outgoing OSC on another host or different ports, you currently
  need to change `OSC_HOST`, `OSC_RECEIVE_PORT`, or `OSC_SEND_PORT` in
  `src/OSCManager.h` and rebuild.

## Source of truth

The current OSC implementation lives here:

- `src/OSCManager.h`
- `src/OSCManager.cpp`
- `src/Skeleton.cpp`
- `src/animataUI.cpp`
- `src/IO.cpp`
